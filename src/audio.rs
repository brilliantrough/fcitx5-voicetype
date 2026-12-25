//! One manager owns capture, always warm or leased to one recognition session.

use anyhow::{bail, Context, Result};
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use cpal::{FromSample, Sample, SampleFormat, SizedSample};
use std::collections::VecDeque;
use std::sync::{mpsc as control, Arc, Mutex};
use std::time::{Duration, Instant};
use tokio::sync::{mpsc, oneshot};

pub const TARGET_RATE: u32 = 16_000;
const WINDOW: Duration = Duration::from_millis(500);
const PRE_ROLL: usize = TARGET_RATE as usize * 2 * WINDOW.as_millis() as usize / 1000;

#[derive(Default)]
struct Buffer {
    generation: u64,
    opening: Option<oneshot::Sender<Result<()>>>,
    stream: Option<u64>,
    silent_bytes: usize,
    recent: VecDeque<(Instant, Vec<u8>)>,
    bytes: usize,
    active: Option<mpsc::UnboundedSender<Result<Vec<u8>>>>,
    error: Option<String>,
}

impl Buffer {
    // A paused source leaves a hole in wall time. Limit both sample count and age.
    fn expire(&mut self, now: Instant) {
        while let Some((end, pcm)) = self.recent.front_mut() {
            let remaining = WINDOW.saturating_sub(now.saturating_duration_since(*end));
            let valid = (remaining.as_nanos() * TARGET_RATE as u128 / 1_000_000_000) as usize * 2;
            let discard = pcm
                .len()
                .saturating_sub(valid)
                .max(self.bytes.saturating_sub(PRE_ROLL));
            if discard < pcm.len() {
                pcm.drain(..discard);
                self.bytes -= discard;
                break;
            }
            self.bytes -= pcm.len();
            self.recent.pop_front();
        }
    }

    fn push(&mut self, pcm: Vec<u8>, now: Instant) {
        self.error = None;
        if let Some(tx) = &self.active {
            let _ = tx.send(Ok(pcm));
            return;
        }
        self.bytes += pcm.len();
        self.recent.push_back((now, pcm));
        self.expire(now);
    }

    // Snapshot and subscribe under the same lock: no gap and no duplicate frames.
    fn begin(&mut self, now: Instant) -> Result<Frames> {
        if let Some(message) = &self.error {
            bail!("{message}");
        }
        self.expire(now);
        let (tx, rx) = mpsc::unbounded_channel();
        if !self.recent.is_empty() {
            let mut audio = Vec::with_capacity(self.bytes);
            for (_, pcm) in self.recent.drain(..) {
                audio.extend_from_slice(&pcm);
            }
            self.bytes = 0;
            let _ = tx.send(Ok(audio));
        }
        self.active = Some(tx);
        Ok(rx)
    }

    fn end(&mut self) {
        self.opening = None;
        self.active = None;
    }

    fn fail(&mut self, message: String) {
        self.recent.clear();
        self.bytes = 0;
        if let Some(tx) = self.opening.take() {
            let _ = tx.send(Err(anyhow::anyhow!("{message}")));
        }
        if let Some(tx) = self.active.take() {
            let _ = tx.send(Err(anyhow::anyhow!("{message}")));
        }
        self.error = Some(message);
    }
}

type Shared = Arc<Mutex<Buffer>>;
type Frames = mpsc::UnboundedReceiver<Result<Vec<u8>>>;

pub struct Pending {
    frames: Result<Frames>,
    opened: Option<oneshot::Receiver<Result<()>>>,
}

impl Pending {
    pub async fn ready(self) -> Result<Frames> {
        if let Some(opened) = self.opened {
            opened.await.context("microphone opening cancelled")??;
        }
        self.frames
    }
}

enum Control {
    Acquire(u64),
    Release(u64),
    Fault(u64, String),
    Stop,
}

#[derive(Clone)]
pub struct Lease {
    buffer: Shared,
    generation: u64,
    control: Option<control::Sender<Control>>,
}

impl Lease {
    pub fn release(&self) {
        let mut b = self.buffer.lock().unwrap();
        if b.generation != self.generation || b.active.is_none() {
            return;
        }
        b.end();
        if let Some(tx) = &self.control {
            b.stream = None;
            let _ = tx.send(Control::Release(self.generation));
        }
    }
}

// The stream ID changes on every reopen, even within the same session.
#[derive(Clone)]
struct Sink {
    buffer: Shared,
    stream: u64,
    control: control::Sender<Control>,
}

impl Sink {
    fn push(&self, pcm: Vec<u8>, now: Instant) {
        let mut b = self.buffer.lock().unwrap();
        if b.stream != Some(self.stream) {
            return;
        }
        if b.active.is_some() && pcm.iter().all(|&byte| byte == 0) {
            b.silent_bytes += pcm.len();
            if b.silent_bytes >= TARGET_RATE as usize * 2 * 5 {
                b.fail("麦克风连续 5 秒无信号，请检查静音和输入设备".into());
                b.stream = None;
                let _ = self
                    .control
                    .send(Control::Fault(self.stream, "microphone muted".into()));
                return;
            }
        } else {
            b.silent_bytes = 0;
        }
        b.push(pcm, now);
    }

    fn fault(&self, reason: String) {
        let mut b = self.buffer.lock().unwrap();
        if b.stream == Some(self.stream) {
            b.stream = None;
            let _ = self.control.send(Control::Fault(self.stream, reason));
        }
    }
}

pub struct Mic {
    buffer: Shared,
    control: control::Sender<Control>,
    pre_roll: bool,
    worker: std::thread::JoinHandle<()>,
}

impl Mic {
    pub fn new(device: String, pre_roll: bool) -> Self {
        #[cfg(windows)]
        let watch = (device.is_empty() && !cfg!(voicetype_fixture))
            .then_some(default_changed as fn(&_) -> bool);
        #[cfg(not(windows))]
        let watch = None;
        Self::spawn(
            pre_roll,
            move |sink| {
                if cfg!(voicetype_fixture) {
                    Ok(None)
                } else {
                    start(&device, sink).map(Some)
                }
            },
            watch,
        )
    }

    fn spawn<S: 'static>(
        pre_roll: bool,
        open: impl FnMut(Sink) -> Result<S> + Send + 'static,
        watch: Option<fn(&S) -> bool>,
    ) -> Self {
        let buffer = Shared::default();
        let target = buffer.clone();
        let (control, commands) = control::channel();
        let sender = control.clone();
        let worker = std::thread::spawn(move || {
            #[cfg(windows)]
            let Some(_com) = Com::init() else {
                target
                    .lock()
                    .unwrap()
                    .fail("COM MTA initialization failed".into());
                return;
            };
            manage(pre_roll, target, sender, commands, open, watch);
        });
        Self {
            buffer,
            control,
            pre_roll,
            worker,
        }
    }

    pub fn acquire(&self) -> (Lease, Pending) {
        let mut b = self.buffer.lock().unwrap();
        b.generation += 1;
        b.silent_bytes = 0;
        if !self.pre_roll {
            b.error = None;
            b.stream = None;
        }
        let generation = b.generation;
        let frames = b.begin(Instant::now());
        let opened = (!self.pre_roll).then(|| {
            let (tx, rx) = oneshot::channel();
            b.opening = Some(tx);
            if self.control.send(Control::Acquire(generation)).is_err() {
                b.fail("audio manager unavailable".into());
            }
            rx
        });
        (
            Lease {
                buffer: self.buffer.clone(),
                generation,
                control: (!self.pre_roll).then(|| self.control.clone()),
            },
            Pending { frames, opened },
        )
    }

    pub fn close(self) {
        {
            let mut b = self.buffer.lock().unwrap();
            b.stream = None;
            b.end();
        }
        let _ = self.control.send(Control::Stop);
        let _ = self.worker.join();
    }
}

// Only this thread owns streams. A driver may block in open or join a callback in Drop.
fn manage<S>(
    warm: bool,
    buffer: Shared,
    control: control::Sender<Control>,
    commands: control::Receiver<Control>,
    mut open: impl FnMut(Sink) -> Result<S>,
    watch: Option<fn(&S) -> bool>,
) {
    let mut stream: Option<S> = None;
    let mut generation = 0;
    let mut id = 0;
    let mut retry = true;
    let mut opening = warm;
    loop {
        if opening {
            opening = false;
            drop(stream.take());
            id += 1;
            {
                let mut b = buffer.lock().unwrap();
                if !warm && (b.generation != generation || b.active.is_none()) {
                    continue;
                }
                b.stream = Some(id);
            }
            let result = open(Sink {
                buffer: buffer.clone(),
                stream: id,
                control: control.clone(),
            });
            let mut b = buffer.lock().unwrap();
            if b.stream != Some(id) {
                if warm || (b.generation == generation && b.active.is_some()) {
                    b.fail("microphone failed during opening".into());
                }
                drop(b);
                drop(result);
                continue;
            }
            match result {
                Ok(s) => {
                    b.error = None;
                    stream = Some(s);
                    if let Some(tx) = b.opening.take() {
                        let _ = tx.send(Ok(()));
                    }
                }
                Err(e) => {
                    b.stream = None;
                    b.fail(format!("{e:#}"));
                }
            }
        }
        let command = if warm && stream.is_none() {
            match commands.recv_timeout(Duration::from_secs(5)) {
                Ok(c) => c,
                Err(control::RecvTimeoutError::Timeout) => {
                    opening = true;
                    continue;
                }
                Err(_) => break,
            }
        } else if let (Some(check), Some(s)) = (watch, &stream) {
            match commands.recv_timeout(Duration::from_secs(1)) {
                Ok(c) => c,
                Err(control::RecvTimeoutError::Timeout) => {
                    if !check(s) {
                        continue;
                    }
                    buffer.lock().unwrap().stream = None;
                    opening = true;
                    continue;
                }
                Err(_) => break,
            }
        } else {
            let Ok(c) = commands.recv() else {
                break;
            };
            c
        };
        match command {
            Control::Stop => break,
            Control::Acquire(gen) => {
                generation = gen;
                retry = true;
                opening = true;
            }
            Control::Release(gen) if gen == generation => drop(stream.take()),
            Control::Fault(epoch, reason) if id == epoch && stream.is_some() => {
                drop(stream.take());
                let mut b = buffer.lock().unwrap();
                if warm {
                    b.fail(reason);
                } else if b.generation == generation && b.active.is_some() {
                    if retry {
                        retry = false;
                        opening = true;
                    } else {
                        b.fail(reason);
                    }
                }
            }
            _ => {}
        }
    }
}

#[cfg(windows)]
struct Com;
#[cfg(windows)]
#[link(name = "ole32")]
extern "system" {
    fn CoInitializeEx(reserved: *mut std::ffi::c_void, mode: u32) -> i32;
    fn CoUninitialize();
}
#[cfg(windows)]
impl Com {
    fn init() -> Option<Self> {
        if unsafe { CoInitializeEx(std::ptr::null_mut(), 0) } >= 0 {
            Some(Self)
        } else {
            None
        }
    }
}
#[cfg(windows)]
impl Drop for Com {
    fn drop(&mut self) {
        unsafe { CoUninitialize() };
    }
}

#[cfg(windows)]
fn default_changed(current: &Option<(cpal::Stream, cpal::Device)>) -> bool {
    use cpal::platform::DeviceInner::Wasapi;
    let Some((_, old)) = current else {
        return false;
    };
    let Some(new) = cpal::default_host().default_input_device() else {
        return true;
    };
    match (old.as_inner(), new.as_inner()) {
        (Wasapi(a), Wasapi(b)) => a != b,
    }
}

fn start(device_name: &str, sink: Sink) -> Result<(cpal::Stream, cpal::Device)> {
    let host = cpal::default_host();
    #[cfg(target_os = "linux")]
    let device_name = if device_name.is_empty() {
        "pipewire"
    } else {
        device_name
    };
    let device = if device_name.is_empty() {
        None
    } else {
        host.input_devices()
            .ok()
            .and_then(|mut devs| devs.find(|d| d.name().is_ok_and(|n| n.contains(device_name))))
    }
    .or_else(|| host.default_input_device())
    .context("no audio input device")?;
    let supported = device
        .default_input_config()
        .context("no default input config")?;
    let config: cpal::StreamConfig = supported.clone().into();

    let stream = match supported.sample_format() {
        SampleFormat::F32 => build::<f32>(&device, &config, sink)?,
        SampleFormat::I16 => build::<i16>(&device, &config, sink)?,
        SampleFormat::U16 => build::<u16>(&device, &config, sink)?,
        SampleFormat::I32 => build::<i32>(&device, &config, sink)?,
        other => bail!("unsupported sample format {other:?}"),
    };
    stream.play().context("failed to start input stream")?;
    Ok((stream, device))
}

fn build<T: SizedSample>(
    device: &cpal::Device,
    config: &cpal::StreamConfig,
    sink: Sink,
) -> Result<cpal::Stream>
where
    f32: FromSample<T>,
{
    let channels = config.channels.max(1) as usize;
    let rate = config.sample_rate.0;
    let errors = sink.clone();
    device
        .build_input_stream(
            config,
            move |data: &[T], _| {
                let now = Instant::now();
                let mono: Vec<f32> = data
                    .chunks(channels)
                    .map(|f| f.iter().map(|&s| f32::from_sample(s)).sum::<f32>() / channels as f32)
                    .collect();
                let pcm = to_pcm16k(&mono, rate);
                sink.push(pcm, now);
            },
            move |e| errors.fault(e.to_string()),
            None,
        )
        .context("failed to build input stream")
}

/// Linear resample to 16 kHz and pack as little-endian i16.
pub fn to_pcm16k(samples: &[f32], from_rate: u32) -> Vec<u8> {
    let ratio = TARGET_RATE as f64 / from_rate as f64;
    let n = (samples.len() as f64 * ratio) as usize;
    let mut out = Vec::with_capacity(n * 2);
    for i in 0..n {
        let pos = i as f64 / ratio;
        let idx = pos as usize;
        let frac = (pos - idx as f64) as f32;
        let s0 = samples.get(idx).copied().unwrap_or(0.0);
        let s1 = samples.get(idx + 1).copied().unwrap_or(s0);
        let s = s0 * (1.0 - frac) + s1 * frac;
        out.extend_from_slice(&((s.clamp(-1.0, 1.0) * i16::MAX as f32) as i16).to_le_bytes());
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    struct FakeStream(Sink, control::Sender<u64>);

    impl Drop for FakeStream {
        fn drop(&mut self) {
            // Like a driver joining its last callback: deadlocks if the manager holds the lock.
            self.0.push(vec![99, 0], Instant::now());
            self.1.send(self.0.stream).unwrap();
        }
    }

    const WAIT: Duration = Duration::from_secs(3);

    #[tokio::test]
    async fn cancelled_open_and_reopen_discard_late_streams_and_frames() {
        let (opened, streams) = control::channel();
        let (resume, gate) = control::channel();
        let (closed, dropped) = control::channel();
        let mic = Mic::spawn(
            false,
            move |sink| {
                opened.send(sink.clone()).unwrap();
                gate.recv_timeout(WAIT).unwrap();
                Ok(FakeStream(sink, closed.clone()))
            },
            None,
        );
        let next = || streams.recv_timeout(WAIT).unwrap();
        let released = |s: &Sink| assert_eq!(dropped.recv_timeout(WAIT).unwrap(), s.stream);
        let (first, pending) = mic.acquire();
        let old = next();
        first.release();
        assert!(tokio::time::timeout(WAIT, pending.ready())
            .await
            .unwrap()
            .is_err());
        resume.send(()).unwrap();
        released(&old);
        old.fault("idle".into());
        old.push(vec![1], Instant::now());
        assert_eq!(mic.buffer.lock().unwrap().bytes, 0);

        let (second, pending) = mic.acquire();
        let live = next();
        resume.send(()).unwrap();
        let mut frames = pending.ready().await.unwrap();
        first.release();
        old.push(vec![2], Instant::now());
        live.push(vec![3], Instant::now());
        assert_eq!(frames.try_recv().unwrap().unwrap(), [3]);
        live.fault("unplugged".into());
        released(&live);
        let retry = next();
        second.release();
        resume.send(()).unwrap();
        released(&retry);
        retry.fault("late".into());
        assert!(frames.is_closed() && frames.is_empty());
        mic.close();
        assert!(streams.try_recv().is_err());
    }

    #[tokio::test]
    async fn on_demand_recovers_once_and_releases_on_silence() {
        let (opened, streams) = control::channel();
        let (closed, dropped) = control::channel();
        let mic = Mic::spawn(
            false,
            move |sink| {
                opened.send(sink.clone()).unwrap();
                Ok(FakeStream(sink, closed.clone()))
            },
            None,
        );
        let (lease, pending) = mic.acquire();
        let mut frames = pending.ready().await.unwrap();
        let original = streams.recv_timeout(WAIT).unwrap();
        original.fault("device lost".into());
        assert_eq!(dropped.recv_timeout(WAIT).unwrap(), original.stream);
        let replacement = streams.recv_timeout(WAIT).unwrap();
        original.push(vec![1], Instant::now());
        replacement.push(vec![2], Instant::now());
        assert_eq!(frames.try_recv().unwrap().unwrap(), [2]);
        replacement.push(vec![0; 160_000], Instant::now());
        assert!(frames
            .try_recv()
            .unwrap()
            .unwrap_err()
            .to_string()
            .contains("静音"));
        assert_eq!(dropped.recv_timeout(WAIT).unwrap(), replacement.stream);
        lease.release();
        let (lease, pending) = mic.acquire();
        let frames = pending.ready().await.unwrap();
        let current = streams.recv_timeout(WAIT).unwrap();
        lease.release();
        current.push(vec![3], Instant::now());
        assert_eq!(dropped.recv_timeout(WAIT).unwrap(), current.stream);
        assert!(frames.is_empty() && frames.is_closed());
        mic.close();
    }

    #[tokio::test]
    async fn failed_open_never_connects_to_asr() {
        let listener = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        listener.set_nonblocking(true).unwrap();
        let cfg = crate::volc::Config {
            ark_api_key: "fixture".into(),
            plan_url: Some(format!("ws://{}", listener.local_addr().unwrap())),
            ..Default::default()
        };
        let mic = Mic::spawn::<()>(false, |_| bail!("microphone unavailable"), None);
        let (lease, pending) = mic.acquire();
        let err = tokio::time::timeout(WAIT, crate::volc::run(&cfg, pending, |_| {}))
            .await
            .unwrap()
            .unwrap_err();
        assert_eq!(err.to_string(), "microphone unavailable");
        assert_eq!(
            listener.accept().unwrap_err().kind(),
            std::io::ErrorKind::WouldBlock
        );
        lease.release();
        mic.close();
    }

    #[test]
    fn preroll_is_bounded_ordered_and_not_replayed() {
        let mut b = Buffer::default();
        let now = Instant::now();
        b.push(vec![1; 20000], now);
        b.push(vec![2; 6000], now);
        let mut first = b.begin(now).unwrap();
        b.push(vec![3; 400], now);
        b.end();
        b.push(vec![4; 200], now);
        assert_eq!(
            first.try_recv().unwrap().unwrap(),
            [vec![1; 10000], vec![2; 6000]].concat()
        );
        assert_eq!(first.try_recv().unwrap().unwrap(), vec![3; 400]);
        assert!(first.is_closed() && first.is_empty());
        let mut next = b.begin(now).unwrap();
        assert_eq!(next.try_recv().unwrap().unwrap(), vec![4; 200]);
        b.fail("unplugged".into());
        assert!(next.try_recv().unwrap().is_err());
        assert!(b.begin(now).is_err());
        b.push(vec![5; 500], now);
        assert!(b.begin(now + Duration::from_secs(2)).unwrap().is_empty());
    }

    #[test]
    fn interrupted_stream_expires_by_wall_time() {
        let mut b = Buffer::default();
        let start = Instant::now();
        for i in 1..=25 {
            b.push(vec![i; 640], start + Duration::from_millis(20 * i as u64));
        }
        let mut rx = b.begin(start + Duration::from_millis(900)).unwrap();
        let audio = rx.try_recv().unwrap().unwrap();
        assert_eq!(audio.len(), 3200);
        assert_eq!((audio[0], audio[3199]), (21, 25));
    }

    #[test]
    #[ignore = "opens the real microphone locally; never connects or writes audio"]
    fn warm_microphone() {
        let mic = Mic::new(String::new(), true);
        std::thread::sleep(Duration::from_secs(2));
        let mut rx = mic.buffer.lock().unwrap().begin(Instant::now()).unwrap();
        let bytes = rx.try_recv().unwrap().unwrap().len();
        eprintln!("pre-roll: {bytes} bytes");
        assert!((12800..=16000).contains(&bytes));
        std::thread::sleep(Duration::from_millis(350));
        mic.buffer.lock().unwrap().end();
        assert!(!rx.try_recv().unwrap().unwrap().is_empty());
        assert!(rx.is_closed());
        mic.close();
    }

    #[test]
    fn resamples_and_packs() {
        let pcm = to_pcm16k(&[0.0; 480], 48_000);
        assert_eq!(pcm.len(), 160 * 2);
        let pcm = to_pcm16k(&[1.0, 1.0], 16_000);
        assert_eq!(pcm, [0xff, 0x7f, 0xff, 0x7f]);
    }
}
