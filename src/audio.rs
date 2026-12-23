//! A single warm stream feeds either the local pre-roll or one recognition session.

use anyhow::{bail, Context, Result};
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use cpal::{FromSample, Sample, SampleFormat, SizedSample};
use std::collections::VecDeque;
use std::sync::{mpsc as control, Arc, Mutex};
use std::time::{Duration, Instant};
use tokio::sync::mpsc;

pub const TARGET_RATE: u32 = 16_000;
const WINDOW: Duration = Duration::from_millis(500);
const PRE_ROLL: usize = TARGET_RATE as usize * 2 * WINDOW.as_millis() as usize / 1000;

#[derive(Default)]
pub struct Buffer {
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
    pub fn begin(&mut self, now: Instant) -> Result<mpsc::UnboundedReceiver<Result<Vec<u8>>>> {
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

    pub fn end(&mut self) {
        self.active = None;
    }

    fn fail(&mut self, message: String) {
        self.recent.clear();
        self.bytes = 0;
        if let Some(tx) = self.active.take() {
            let _ = tx.send(Err(anyhow::anyhow!("{message}")));
        }
        self.error = Some(message);
    }
}

pub type Shared = Arc<Mutex<Buffer>>;

enum Control {
    Stop,
    Reopen,
}

pub struct Mic {
    pub buffer: Shared,
    stop: control::Sender<Control>,
    worker: std::thread::JoinHandle<()>,
}

impl Mic {
    pub fn new(device: String) -> Self {
        let buffer = Shared::default();
        let target = buffer.clone();
        let (stop, shutdown) = control::channel();
        let faults = stop.clone();
        // Keep ALSA setup and device recovery off the input method event loop.
        let worker = std::thread::spawn(move || loop {
            if cfg!(voicetype_fixture) {
                break;
            }
            match start(&device, target.clone(), faults.clone()) {
                Ok(stream) => {
                    let closing = shutdown.recv();
                    drop(stream);
                    if !matches!(closing, Ok(Control::Reopen)) {
                        break;
                    }
                }
                Err(e) => target.lock().unwrap().fail(format!("{e:#}")),
            }
            if let Ok(Control::Stop) = shutdown.recv_timeout(Duration::from_secs(5)) {
                break;
            }
        });
        Self {
            buffer,
            stop,
            worker,
        }
    }

    pub fn close(self) {
        let _ = self.stop.send(Control::Stop);
        let _ = self.worker.join();
    }
}

fn start(
    device_name: &str,
    buffer: Shared,
    faults: control::Sender<Control>,
) -> Result<cpal::Stream> {
    let host = cpal::default_host();
    let wanted = if device_name.is_empty() {
        "pipewire"
    } else {
        device_name
    };
    let device = host
        .input_devices()
        .ok()
        .and_then(|mut devs| devs.find(|d| d.name().is_ok_and(|n| n.contains(wanted))))
        .or_else(|| host.default_input_device())
        .context("no audio input device")?;
    let supported = device
        .default_input_config()
        .context("no default input config")?;
    let config: cpal::StreamConfig = supported.clone().into();

    let stream = match supported.sample_format() {
        SampleFormat::F32 => build::<f32>(&device, &config, buffer, faults)?,
        SampleFormat::I16 => build::<i16>(&device, &config, buffer, faults)?,
        SampleFormat::U16 => build::<u16>(&device, &config, buffer, faults)?,
        SampleFormat::I32 => build::<i32>(&device, &config, buffer, faults)?,
        other => bail!("unsupported sample format {other:?}"),
    };
    stream.play().context("failed to start input stream")?;
    Ok(stream)
}

fn build<T: SizedSample>(
    device: &cpal::Device,
    config: &cpal::StreamConfig,
    buffer: Shared,
    faults: control::Sender<Control>,
) -> Result<cpal::Stream>
where
    f32: FromSample<T>,
{
    let channels = config.channels.max(1) as usize;
    let rate = config.sample_rate.0;
    let errors = buffer.clone();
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
                buffer.lock().unwrap().push(pcm, now);
            },
            move |e| {
                errors.lock().unwrap().fail(e.to_string());
                let _ = faults.send(Control::Reopen);
            },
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
        let mic = Mic::new(String::new());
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
