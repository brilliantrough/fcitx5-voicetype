//! C ABI used by the fcitx5 addon (`fcitx5/voicetype.cpp`).
//!
//! The addon owns a warm microphone. Only an active session opens a socket.
//! Finish closes that session's PCM queue; freeing it also cancels pending I/O.
//! Events are delivered through the callback from a worker thread; after
//! `vt_session_free` returns no callback is ever invoked again.

mod audio;
mod polish;
mod volc;

use audio::Mic;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::sync::{Arc, Mutex};
use tokio::sync::oneshot;

pub const VT_EVENT_PARTIAL: c_int = 0;
pub const VT_EVENT_FINAL: c_int = 1;
pub const VT_EVENT_ERROR: c_int = 2;
const VT_EVENT_POLISHING: c_int = 3;
const VT_EVENT_FALLBACK: c_int = 4;
const VT_LEVEL_BASE: c_int = 100;

/// All strings are NUL-terminated UTF-8; NULL means empty.
#[repr(C)]
pub struct VtConfig {
    pub ark_api_key: *const c_char,
    pub speech_api_key: *const c_char,
    /// Comma/newline separated.
    pub hotwords: *const c_char,
    pub context: *const c_char,
    pub mic: *const Mic,
}

pub type VtCallback = unsafe extern "C" fn(user: *mut c_void, kind: c_int, text: *const c_char);

struct Callback {
    cb: VtCallback,
    user: usize,
}

pub struct VtSession {
    buffer: audio::Shared,
    cancel: oneshot::Sender<()>,
    callback: Arc<Mutex<Option<Callback>>>,
}

unsafe fn cstr(p: *const c_char) -> String {
    if p.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(p) }
            .to_string_lossy()
            .trim()
            .to_string()
    }
}

/// # Safety
/// `device` is null or points to a NUL-terminated name.
#[no_mangle]
pub unsafe extern "C" fn vt_mic_new(device: *const c_char) -> *mut Mic {
    Box::into_raw(Box::new(Mic::new(unsafe { cstr(device) })))
}

/// # Safety
/// Free each microphone returned by vt_mic_new exactly once after its session.
#[no_mangle]
pub unsafe extern "C" fn vt_mic_free(mic: *mut Mic) {
    if !mic.is_null() {
        unsafe { Box::from_raw(mic) }.close();
    }
}

/// # Safety
/// `cfg` and its microphone must be valid; `cb` must stay callable until
/// `vt_session_free` returns.
#[no_mangle]
pub unsafe extern "C" fn vt_session_start(
    cfg: *const VtConfig,
    cb: VtCallback,
    user: *mut c_void,
) -> *mut VtSession {
    let c = &*cfg;
    let cfg = volc::Config {
        ark_api_key: cstr(c.ark_api_key),
        speech_api_key: cstr(c.speech_api_key),
        hotwords: cstr(c.hotwords)
            .split([',', '，', '\n'])
            .map(str::trim)
            .filter(|w| !w.is_empty())
            .map(str::to_string)
            .collect(),
        context: cstr(c.context),
    };
    let buffer = (*c.mic).buffer.clone();
    let audio = buffer.lock().unwrap().begin(std::time::Instant::now());
    let (cancel, cancelled) = oneshot::channel();
    let callback = Arc::new(Mutex::new(Some(Callback {
        cb,
        user: user as usize,
    })));
    let cb_worker = Arc::clone(&callback);
    std::thread::Builder::new()
        .name("voicetype".into())
        .spawn(move || {
            let emit = |kind: c_int, text: &str| {
                if let Some(c) = cb_worker.lock().unwrap().as_ref() {
                    let text = CString::new(text.replace('\0', " ")).unwrap();
                    unsafe { (c.cb)(c.user as *mut c_void, kind, text.as_ptr()) };
                }
            };
            let body = || -> anyhow::Result<()> {
                let audio_rx = audio?;
                let rt = tokio::runtime::Builder::new_current_thread()
                    .enable_all()
                    .build()?;
                rt.block_on(async {
                    tokio::select! {
                        biased;
                        _ = cancelled => Ok(()),
                        result = async {
                            let enabled = polish::dir().is_some_and(|d| d.join("polish.enabled").is_file());
                            let raw = volc::run(&cfg, audio_rx, |ev| match ev {
                                volc::Event::Level(peak) => emit(VT_LEVEL_BASE + peak, ""),
                                volc::Event::Partial(t) => emit(VT_EVENT_PARTIAL, &t),
                            }).await?;
                            let raw = raw.unwrap_or_default();
                            if enabled && !raw.trim().is_empty() {
                                emit(VT_EVENT_POLISHING, &raw);
                                match polish::edit(&raw, &cfg.hotwords).await {
                                    Ok(text) => emit(VT_EVENT_FINAL, &text),
                                    Err(error) => emit(VT_EVENT_FALLBACK, polish::reason(&error)),
                                }
                            } else {
                                emit(VT_EVENT_FINAL, &raw);
                            }
                            Ok(())
                        } => result,
                    }
                })
            };
            // A panic must not leave the addon waiting forever: report it.
            match std::panic::catch_unwind(std::panic::AssertUnwindSafe(body)) {
                Ok(Ok(())) => {}
                Ok(Err(e)) => emit(VT_EVENT_ERROR, &format!("{e:#}")),
                Err(p) => {
                    let msg = p
                        .downcast_ref::<&str>()
                        .map(|s| s.to_string())
                        .or_else(|| p.downcast_ref::<String>().cloned())
                        .unwrap_or_else(|| "unknown panic".into());
                    emit(VT_EVENT_ERROR, &format!("internal error: {msg}"));
                }
            }
        })
        .expect("failed to spawn voicetype worker");
    Box::into_raw(Box::new(VtSession {
        buffer,
        cancel,
        callback,
    }))
}

/// Stops recording and requests the final transcript (delivered via callback).
///
/// # Safety
/// `s` must come from `vt_session_start` and not yet be freed.
#[no_mangle]
pub unsafe extern "C" fn vt_session_finish(s: *mut VtSession) {
    if let Some(s) = unsafe { s.as_ref() } {
        s.buffer.lock().unwrap().end();
    }
}

/// Cancels the session if still running and releases it. Blocks until any
/// in-flight callback has returned; no callback fires afterwards.
///
/// # Safety
/// `s` must come from `vt_session_start` and not yet be freed.
#[no_mangle]
pub unsafe extern "C" fn vt_session_free(s: *mut VtSession) {
    if s.is_null() {
        return;
    }
    let s = unsafe { Box::from_raw(s) };
    s.callback.lock().unwrap().take();
    let _ = s.cancel.send(());
    s.buffer.lock().unwrap().end();
}
