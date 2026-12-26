//! Desktop host C ABI (`include/voicetype/core_api.h`).
//!
//! The host owns the microphone. Only an active session opens a socket.
//! Finish closes that session's PCM queue; freeing it also cancels pending I/O.
//! Events are delivered through the callback from a worker thread; after
//! `vt_session_free` returns no callback is ever invoked again.

mod audio;
mod config;
mod corrections;
mod polish;
mod volc;

use audio::Mic;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::sync::{Arc, Mutex};
use tokio::sync::oneshot;

// Reject a stale production library before the input harness starts Fcitx.
#[cfg(voicetype_fixture)]
#[no_mangle]
pub static VT_OFFLINE_FIXTURE: u8 = 1;

// Only the isolated test cdylib accepts ports, never a configurable remote host.
#[cfg(voicetype_fixture)]
fn fixture_url(scheme: &str, port: &str) -> anyhow::Result<String> {
    let port: u16 = std::env::var(port)?.parse()?;
    Ok(format!("{scheme}://127.0.0.1:{port}/"))
}

pub const VT_EVENT_PARTIAL: c_int = 0;
pub const VT_EVENT_FINAL: c_int = 1;
pub const VT_EVENT_ERROR: c_int = 2;
const VT_EVENT_POLISHING: c_int = 3;
const VT_EVENT_FALLBACK: c_int = 4;
const VT_EVENT_ORIGINAL: c_int = 5;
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
    lease: audio::Lease,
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
/// Keys are null or NUL-terminated. Invalid single-file configurations never enable capture.
#[no_mangle]
pub unsafe extern "C" fn vt_has_asr_config(
    ark_key: *const c_char,
    speech_key: *const c_char,
) -> c_int {
    let keys = volc::Config {
        ark_api_key: unsafe { cstr(ark_key) },
        speech_api_key: unsafe { cstr(speech_key) },
        ..Default::default()
    };
    match config::Source::load().and_then(|source| {
        #[cfg(unix)]
        if matches!(source, config::Source::Legacy(_)) {
            return Ok(keys);
        }
        source.asr(keys)
    }) {
        Ok(cfg) => (!cfg.ark_api_key.is_empty() || !cfg.speech_api_key.is_empty()) as c_int,
        Err(e) => {
            eprintln!("voicetype: {e:#}");
            0
        }
    }
}

/// # Safety
/// `device` is null or points to a NUL-terminated name.
#[no_mangle]
pub unsafe extern "C" fn vt_mic_new(device: *const c_char) -> *mut Mic {
    unsafe { vt_mic_new_with_mode(device, 1) }
}

/// # Safety
/// `device` is null or points to a NUL-terminated name.
#[no_mangle]
pub unsafe extern "C" fn vt_mic_new_with_mode(
    device: *const c_char,
    pre_roll_enabled: c_int,
) -> *mut Mic {
    Box::into_raw(Box::new(Mic::new(
        unsafe { cstr(device) },
        pre_roll_enabled != 0,
    )))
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
/// Non-null pointers must be valid. A null config, missing mic or worker startup
/// failure returns null without callbacks. `cb` must stay callable until
/// `vt_session_free` returns. Copy data and post asynchronously; do not free inside `cb`.
#[no_mangle]
pub unsafe extern "C" fn vt_session_start(
    cfg: *const VtConfig,
    cb: VtCallback,
    user: *mut c_void,
) -> *mut VtSession {
    let Some(c) = cfg.as_ref().filter(|c| !c.mic.is_null()) else {
        return std::ptr::null_mut();
    };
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
        ..Default::default()
    };
    let (lease, audio) = unsafe { &*c.mic }.acquire();
    let recording = lease.clone();
    let (cancel, cancelled) = oneshot::channel();
    let callback = Arc::new(Mutex::new(Some(Callback {
        cb,
        user: user as usize,
    })));
    let cb_worker = Arc::clone(&callback);
    if std::thread::Builder::new()
        .name("voicetype".into())
        .spawn(move || {
            let emit = |kind: c_int, text: &str| {
                if let Some(c) = cb_worker.lock().unwrap().as_ref() {
                    let text = CString::new(text.replace('\0', " ")).unwrap();
                    unsafe { (c.cb)(c.user as *mut c_void, kind, text.as_ptr()) };
                }
            };
            let body = || -> anyhow::Result<()> {
                let rt = tokio::runtime::Builder::new_current_thread()
                    .enable_all()
                    .build()?;
                rt.block_on(async {
                    tokio::select! {
                        biased;
                        _ = cancelled => Ok(()),
                        result = async {
                            let source = config::Source::load()?;
                            let cfg = source.asr(cfg)?;
                            let enabled = source.polish_enabled();
                            let raw = volc::run(&cfg, audio, |ev| match ev {
                                volc::Event::Level(peak) => emit(VT_LEVEL_BASE + peak, ""),
                                volc::Event::Partial(t) => emit(VT_EVENT_PARTIAL, &t),
                            }).await?;
                            recording.release();
                            deliver(raw.as_deref().unwrap_or_default(), &source, enabled, &cfg.hotwords, emit).await;
                            Ok(())
                        } => result,
                    }
                })
            };
            // A panic must not leave the addon waiting forever: report it.
            let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(body));
            recording.release();
            match result {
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
        .is_err()
    {
        lease.release();
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(VtSession {
        lease,
        cancel,
        callback,
    }))
}

async fn deliver(
    raw: &str,
    source: &config::Source,
    polish_enabled: bool,
    hotwords: &[String],
    mut emit: impl FnMut(c_int, &str),
) {
    if raw.trim().is_empty() {
        emit(VT_EVENT_FINAL, raw);
        return;
    }
    let correction = source.corrections(raw);
    let fallback = correction.text.as_deref().unwrap_or(raw);
    if correction.text.is_some() {
        emit(VT_EVENT_ORIGINAL, raw);
    }
    if !polish_enabled {
        emit(VT_EVENT_FINAL, fallback);
        return;
    }
    emit(VT_EVENT_POLISHING, fallback);
    match polish::edit(source, raw, hotwords, &correction.hints).await {
        Ok(edited) => emit(VT_EVENT_FINAL, &edited),
        Err(error) => emit(VT_EVENT_FALLBACK, polish::reason(&error)),
    }
}

/// Stops recording and requests the final transcript (delivered via callback).
///
/// # Safety
/// `s` must come from `vt_session_start` and not yet be freed.
#[no_mangle]
pub unsafe extern "C" fn vt_session_finish(s: *mut VtSession) {
    if let Some(s) = unsafe { s.as_ref() } {
        s.lease.release();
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
    s.lease.release();
    s.callback.lock().unwrap().take();
    let _ = s.cancel.send(());
}

#[test]
fn start_rejects_missing_inputs() {
    use std::ptr::{null, null_mut};
    extern "C" fn callback(_: *mut c_void, _: c_int, _: *const c_char) {}
    let cfg = VtConfig {
        ark_api_key: null(),
        speech_api_key: null(),
        hotwords: null(),
        context: null(),
        mic: null(),
    };
    for input in [null(), &cfg] {
        assert!(unsafe { vt_session_start(input, callback, null_mut()) }.is_null());
    }
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;
    use std::fs;

    #[tokio::test]
    async fn local_corrections_keep_original_and_reload_without_polish() {
        let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        fs::create_dir(&dir).unwrap();
        let file = dir.join("corrections.json");
        for (enabled, expected) in [(true, "使用Blue"), (false, "使用蓝图")] {
            let book = serde_json::json!({"enabled": enabled, "words": {"蓝图": "Blue"}});
            fs::write(&file, book.to_string()).unwrap();
            let mut events = Vec::new();
            deliver(
                "使用蓝图",
                &config::Source::Legacy(Some(dir.clone())),
                false,
                &[],
                |kind, text| {
                    events.push((kind, text.to_owned()));
                },
            )
            .await;
            if enabled {
                assert_eq!(events.remove(0), (VT_EVENT_ORIGINAL, "使用蓝图".into()));
            }
            assert_eq!(events, [(VT_EVENT_FINAL, expected.to_owned())]);
        }
        fs::remove_dir_all(dir).unwrap();
    }
}
