//! 豆包流式语音识别 (VolcEngine streaming ASR, v3 binary protocol) over the
//! `bigmodel_async` bidirectional endpoint with two-pass recognition.

use anyhow::{bail, ensure, Context, Result};
use flate2::{read::GzDecoder, write::GzEncoder, Compression};
use futures_util::{SinkExt, StreamExt};
use serde_json::{json, Value};
#[cfg(unix)]
use std::fs;
use std::io::{Read, Write};
#[cfg(unix)]
use std::path::Path;
use std::time::Duration;
use tokio::net::TcpStream;
use tokio::sync::mpsc;
use tokio_tungstenite::tungstenite::{client::IntoClientRequest, http::HeaderValue, Message};
use tokio_tungstenite::{MaybeTlsStream, WebSocketStream};

/// 火山方舟 Agent Plan gateway: Ark API key, model 2.0 only.
const URL_PLAN: &str = "wss://openspeech.bytedance.com/api/v3/plan/sauc/bigmodel_async";
/// 豆包语音 console gateway: speech API key, models 2.0 and 1.0.
const URL_SPEECH: &str = "wss://openspeech.bytedance.com/api/v3/sauc/bigmodel_async";
const RESOURCE_V2: &str = "volc.seedasr.sauc.duration";
const RESOURCE_V1: &str = "volc.bigasr.sauc.duration";
/// 200 ms of 16 kHz s16le per packet (the documented sweet spot).
const SEGMENT_BYTES: usize = 16_000 * 2 * 200 / 1000;
const CONNECT_TIMEOUT: Duration = Duration::from_secs(15);
const IDLE_TIMEOUT: Duration = Duration::from_secs(120);
const FINAL_TIMEOUT: Duration = Duration::from_secs(30);

// Frame header fields.
const MSG_CLIENT_FULL_REQUEST: u8 = 0b0001;
const MSG_CLIENT_AUDIO_ONLY: u8 = 0b0010;
const MSG_SERVER_FULL_RESPONSE: u8 = 0b1001;
const MSG_SERVER_ERROR: u8 = 0b1111;
const FLAG_POS_SEQUENCE: u8 = 0b0001;
const FLAG_NEG_WITH_SEQUENCE: u8 = 0b0011;
const FLAG_SERVER_LAST: u8 = 0b0010;
const SERIALIZATION_NONE: u8 = 0b0000;
const SERIALIZATION_JSON: u8 = 0b0001;
const COMPRESSION_GZIP: u8 = 0b0001;

#[derive(Debug, Default, Clone)]
pub struct Config {
    pub ark_api_key: String,
    pub speech_api_key: String,
    pub hotwords: Vec<String>,
    pub context: String,
    pub plan_url: Option<String>,
    pub speech_url: Option<String>,
    pub resource_v2: Option<String>,
    pub resource_v1: Option<String>,
}

#[derive(Debug, PartialEq, Eq)]
pub struct Route {
    pub url: String,
    pub api_key: String,
    pub resource_id: String,
}

impl Config {
    /// Applies optional provider selection and VolcEngine overrides from `asr.json`.
    /// Non-VolcEngine preset providers fail fast with a clear message instead of opening a socket.
    #[cfg(unix)]
    pub fn apply_asr_file(&mut self, dir: Option<&Path>) -> Result<()> {
        let Some(dir) = dir else {
            return Ok(());
        };
        let path = dir.join("asr.json");
        let meta = match fs::symlink_metadata(&path) {
            Ok(meta) => meta,
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(()),
            Err(e) => return Err(e).context("failed to stat asr.json"),
        };
        ensure!(meta.is_file(), "expected regular asr.json");
        self.apply_asr(&crate::config::read_secure_json(&path).context("invalid asr.json")?)
    }

    pub fn apply_asr(&mut self, doc: &Value) -> Result<()> {
        let provider = doc["provider"]
            .as_str()
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or("volcengine");
        match provider {
            "volcengine" => {
                let volc = &doc["volcengine"];
                for (field, slot, is_url) in [
                    ("plan_url", &mut self.plan_url, true),
                    ("speech_url", &mut self.speech_url, true),
                    ("resource_v2", &mut self.resource_v2, false),
                    ("resource_v1", &mut self.resource_v1, false),
                ] {
                    if let Some(val) = volc[field]
                        .as_str()
                        .map(str::trim)
                        .filter(|s| !s.is_empty())
                    {
                        if is_url {
                            ensure!(
                                val.starts_with("wss://") || val.starts_with("ws://"),
                                "VolcEngine {field} must start with ws:// or wss://"
                            );
                        }
                        *slot = Some(val.to_owned());
                    }
                }
                Ok(())
            }
            "openai_realtime" => {
                bail!("已选择语音识别「OpenAI Realtime」（即将接入），请在设置中切回火山引擎")
            }
            "iflytek" => {
                bail!("已选择语音识别「讯飞流式语音」（即将接入），请在设置中切回火山引擎")
            }
            "local_onnx" => {
                bail!("已选择语音识别「本地 ONNX」（即将接入），请在设置中切回火山引擎")
            }
            other => bail!("未知的语音识别服务配置：{other}"),
        }
    }

    /// Gateways to try in order: Ark plan (2.0), then speech console 2.0, then 1.0.
    pub fn routes(&self) -> Vec<Route> {
        let plan_url = self.plan_url.as_deref().unwrap_or(URL_PLAN);
        let speech_url = self.speech_url.as_deref().unwrap_or(URL_SPEECH);
        let res_v2 = self.resource_v2.as_deref().unwrap_or(RESOURCE_V2);
        let res_v1 = self.resource_v1.as_deref().unwrap_or(RESOURCE_V1);
        let mut out = Vec::new();
        if !self.ark_api_key.is_empty() {
            out.push(Route {
                url: plan_url.to_owned(),
                api_key: self.ark_api_key.clone(),
                resource_id: res_v2.to_owned(),
            });
        }
        if !self.speech_api_key.is_empty() {
            for resource_id in [res_v2, res_v1] {
                out.push(Route {
                    url: speech_url.to_owned(),
                    api_key: self.speech_api_key.clone(),
                    resource_id: resource_id.to_owned(),
                });
            }
        }
        out
    }
}

pub enum Event {
    Level(i32),
    /// Cumulative text recognized so far.
    Partial(String),
}

type Ws = WebSocketStream<MaybeTlsStream<TcpStream>>;

/// Opens the first route the gateways accept. A 401/403/404 handshake
/// refusal means "not provisioned here", so the next route is tried.
async fn connect(cfg: &Config) -> Result<Ws> {
    use tokio_tungstenite::tungstenite::Error as WsError;
    let routes = cfg.routes();
    if routes.is_empty() {
        bail!("no API key configured (set ArkApiKey or SpeechApiKey)");
    }
    let mut refused = String::new();
    for route in &routes {
        let id = uuid::Uuid::new_v4().to_string();
        #[cfg(voicetype_fixture)]
        let url = crate::fixture_url("ws", "VT_ASR_PORT")?;
        #[cfg(not(voicetype_fixture))]
        let url = route.url.as_str();
        let mut req = url.into_client_request()?;
        let h = req.headers_mut();
        h.insert("X-Api-Key", HeaderValue::from_str(&route.api_key)?);
        h.insert(
            "X-Api-Resource-Id",
            HeaderValue::from_str(&route.resource_id)?,
        );
        h.insert("X-Api-Connect-Id", HeaderValue::from_str(&id)?);
        h.insert("X-Api-Request-Id", HeaderValue::from_str(&id)?);
        h.insert("X-Api-Sequence", HeaderValue::from_static("-1"));
        let res = tokio::time::timeout(CONNECT_TIMEOUT, tokio_tungstenite::connect_async(req))
            .await
            .map_err(|_| anyhow::anyhow!("timed out connecting to VolcEngine ASR"))?;
        match res {
            Ok((ws, _)) => return Ok(ws),
            Err(WsError::Http(resp)) if matches!(resp.status().as_u16(), 401 | 403 | 404) => {
                refused = format!(
                    "{} ({}) -> HTTP {}",
                    route.url,
                    route.resource_id,
                    resp.status()
                );
            }
            Err(e) => return Err(e).context("failed to connect to VolcEngine ASR"),
        }
    }
    bail!("VolcEngine ASR refused every route, last: {refused}")
}

/// A closed audio channel ends the utterance after all queued PCM is sent.
pub async fn run(
    cfg: &Config,
    audio: crate::audio::Pending,
    on_event: impl FnMut(Event),
) -> Result<Option<String>> {
    let frames = audio.ready().await?;
    stream(connect(cfg).await?, cfg, frames, on_event).await
}

async fn stream(
    socket: Ws,
    cfg: &Config,
    mut audio: mpsc::UnboundedReceiver<Result<Vec<u8>>>,
    mut on_event: impl FnMut(Event),
) -> Result<Option<String>> {
    let (mut write, mut read) = socket.split();
    write
        .send(Message::Binary(full_request(&request_payload(cfg))?.into()))
        .await
        .context("failed to send ASR request")?;

    let mut seq: i32 = 2;
    let mut pcm: Vec<u8> = Vec::new();
    let mut metered = 0;
    let mut finished = false;

    loop {
        let read_timeout = if finished {
            FINAL_TIMEOUT
        } else {
            IDLE_TIMEOUT
        };
        tokio::select! {
            chunk = audio.recv(), if !finished => match chunk {
                Some(chunk) => {
                    let chunk = chunk?;
                    pcm.extend_from_slice(&chunk);
                    if pcm.len() - metered >= 1600 {
                        let peak = pcm[metered..]
                            .as_chunks::<2>()
                            .0
                            .iter()
                            .map(|&s| i16::from_le_bytes(s).unsigned_abs())
                            .max()
                            .unwrap_or(0);
                        on_event(Event::Level(i32::from(peak) * 100 / 32768));
                        metered = pcm.len();
                    }
                    while pcm.len() >= SEGMENT_BYTES {
                        let seg: Vec<u8> = pcm.drain(..SEGMENT_BYTES).collect();
                        write.send(Message::Binary(audio_request(seq, &seg, false)?.into()))
                            .await.context("failed to send audio packet")?;
                        metered = metered.saturating_sub(SEGMENT_BYTES);
                        seq += 1;
                    }
                }
                None => {
                    write.send(Message::Binary(audio_request(seq, &pcm, true)?.into()))
                        .await.context("failed to send final audio packet")?;
                    finished = true;
                }
            },
            msg = tokio::time::timeout(read_timeout, read.next()) => {
                let Ok(msg) = msg else { bail!("timed out waiting for ASR response") };
                use tokio_tungstenite::tungstenite::{Error as WsError, error::ProtocolError};
                match msg {
                    Some(Ok(Message::Binary(data))) => {
                        let (is_last, text) = parse_frame(&data)?;
                        if is_last {
                            return Ok(Some(text));
                        }
                        if !text.is_empty() {
                            on_event(Event::Partial(text));
                        }
                    }
                    Some(Ok(Message::Close(_))) | None if finished => {
                        // The frontend still has its preedit; do not send a partial to Ark.
                        return Ok(None);
                    }
                    Some(Ok(Message::Close(_))) | None => bail!("ASR socket closed early"),
                    Some(Ok(_)) => {}
                    Some(Err(WsError::Protocol(ProtocolError::ResetWithoutClosingHandshake))) if finished => return Ok(None),
                    Some(Err(WsError::Io(e))) if finished && matches!(e.kind(), std::io::ErrorKind::ConnectionReset | std::io::ErrorKind::UnexpectedEof) => return Ok(None),
                    Some(Err(e)) => bail!("ASR socket error: {e}"),
                }
            }
        }
    }
}

fn request_payload(cfg: &Config) -> Value {
    let mut request = json!({
        "model_name": "bigmodel",
        "enable_itn": true,
        "enable_punc": true,
        "enable_ddc": false,
        "enable_nonstream": true,
        "result_type": "full",
    });
    // Hotwords and free-text context share `corpus.context`, a JSON *string*.
    let mut ctx = serde_json::Map::new();
    if !cfg.hotwords.is_empty() {
        let words: Vec<Value> = cfg.hotwords.iter().map(|w| json!({ "word": w })).collect();
        ctx.insert("hotwords".into(), Value::Array(words));
    }
    if !cfg.context.is_empty() {
        ctx.insert("context_type".into(), json!("dialog_ctx"));
        ctx.insert("context_data".into(), json!([{ "text": cfg.context }]));
    }
    if !ctx.is_empty() {
        request["corpus"] = json!({ "context": Value::Object(ctx).to_string() });
    }
    json!({
        "user": { "uid": "fcitx5-voicetype" },
        "audio": { "format": "pcm", "codec": "raw", "rate": 16000, "bits": 16, "channel": 1 },
        "request": request,
    })
}

fn frame(message_type: u8, flags: u8, serialization: u8, seq: i32, body: &[u8]) -> Result<Vec<u8>> {
    let body = gzip(body)?;
    let mut out = Vec::with_capacity(12 + body.len());
    out.extend_from_slice(&[
        0x11, // protocol v1, header size 1 (4 bytes)
        (message_type << 4) | flags,
        (serialization << 4) | COMPRESSION_GZIP,
        0,
    ]);
    out.extend_from_slice(&seq.to_be_bytes());
    out.extend_from_slice(&(body.len() as u32).to_be_bytes());
    out.extend_from_slice(&body);
    Ok(out)
}

fn full_request(payload: &Value) -> Result<Vec<u8>> {
    frame(
        MSG_CLIENT_FULL_REQUEST,
        FLAG_POS_SEQUENCE,
        SERIALIZATION_JSON,
        1,
        payload.to_string().as_bytes(),
    )
}

/// The last packet carries a negative sequence number and flag 0b0011.
fn audio_request(seq: i32, audio: &[u8], is_last: bool) -> Result<Vec<u8>> {
    let (flags, seq) = if is_last {
        (FLAG_NEG_WITH_SEQUENCE, -seq)
    } else {
        (FLAG_POS_SEQUENCE, seq)
    };
    frame(MSG_CLIENT_AUDIO_ONLY, flags, SERIALIZATION_NONE, seq, audio)
}

/// Returns `(is_last, text)`; server error frames become `Err`.
fn parse_frame(msg: &[u8]) -> Result<(bool, String)> {
    let header = msg.first().map_or(0, |b| (b & 0x0f) as usize * 4);
    if msg.len() < header.max(4) {
        bail!("ASR frame too short");
    }
    let (message_type, flags) = (msg[1] >> 4, msg[1] & 0x0f);
    let (serialization, compression) = (msg[2] >> 4, msg[2] & 0x0f);
    let mut off = header;
    let read_u32 = |off: &mut usize| -> Result<u32> {
        let b = msg.get(*off..*off + 4).context("ASR frame truncated")?;
        *off += 4;
        Ok(u32::from_be_bytes(b.try_into().unwrap()))
    };
    let body = |off: usize, size: usize| -> Result<Vec<u8>> {
        let raw = msg
            .get(off..off + size)
            .context("ASR frame payload truncated")?;
        if compression == COMPRESSION_GZIP && !raw.is_empty() {
            let mut out = Vec::new();
            GzDecoder::new(raw)
                .read_to_end(&mut out)
                .context("gunzip failed")?;
            Ok(out)
        } else {
            Ok(raw.to_vec())
        }
    };
    match message_type {
        MSG_SERVER_FULL_RESPONSE => {
            if flags & FLAG_POS_SEQUENCE != 0 {
                read_u32(&mut off)?; // sequence
            }
            let size = read_u32(&mut off)? as usize;
            let payload = body(off, size)?;
            let text = if serialization == SERIALIZATION_JSON && !payload.is_empty() {
                extract_text(&serde_json::from_slice(&payload).context("bad ASR JSON")?)
            } else {
                String::new()
            };
            Ok((flags & FLAG_SERVER_LAST != 0, text))
        }
        MSG_SERVER_ERROR => {
            let code = read_u32(&mut off)?;
            let size = read_u32(&mut off).unwrap_or(0) as usize;
            let payload = body(off, size).unwrap_or_default();
            bail!(
                "VolcEngine ASR error {code}: {}",
                String::from_utf8_lossy(&payload)
            )
        }
        _ => Ok((false, String::new())),
    }
}

fn extract_text(payload: &Value) -> String {
    let text = payload
        .pointer("/result/text")
        .and_then(Value::as_str)
        .unwrap_or("")
        .trim();
    if !text.is_empty() {
        return text.to_string();
    }
    payload
        .pointer("/result/utterances")
        .and_then(Value::as_array)
        .map(|u| {
            u.iter()
                .filter_map(|u| u["text"].as_str())
                .collect::<String>()
        })
        .unwrap_or_default()
        .trim()
        .to_string()
}

fn gzip(data: &[u8]) -> Result<Vec<u8>> {
    let mut enc = GzEncoder::new(Vec::new(), Compression::fast());
    enc.write_all(data)?;
    Ok(enc.finish()?)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn routes_plan_first_then_speech_v2_v1() {
        let cfg = Config {
            ark_api_key: "ark".into(),
            speech_api_key: "sp".into(),
            ..Default::default()
        };
        let r = cfg.routes();
        assert_eq!(r.len(), 3);
        assert_eq!(
            (
                r[0].url.as_str(),
                r[0].api_key.as_str(),
                r[0].resource_id.as_str()
            ),
            (URL_PLAN, "ark", RESOURCE_V2)
        );
        assert_eq!(
            (r[1].url.as_str(), r[1].resource_id.as_str()),
            (URL_SPEECH, RESOURCE_V2)
        );
        assert_eq!(
            (r[2].url.as_str(), r[2].resource_id.as_str()),
            (URL_SPEECH, RESOURCE_V1)
        );
        assert!(Config::default().routes().is_empty());
    }

    #[cfg(unix)]
    #[test]
    fn asr_file_applies_volc_overrides_and_blocks_planned_providers() {
        use std::os::unix::fs::PermissionsExt;
        let dir = std::env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        fs::create_dir(&dir).unwrap();
        let file = dir.join("asr.json");

        // Missing file -> defaults stay intact
        let mut cfg = Config {
            ark_api_key: "ark".into(),
            ..Default::default()
        };
        cfg.apply_asr_file(Some(&dir)).unwrap();
        assert_eq!(cfg.routes()[0].url, URL_PLAN);

        // VolcEngine overrides with 0600 permissions
        fs::write(
            &file,
            json!({
                "provider": "volcengine",
                "volcengine": {
                    "plan_url": "wss://custom.example/plan",
                    "resource_v2": "custom.v2"
                }
            })
            .to_string(),
        )
        .unwrap();
        fs::set_permissions(&file, fs::Permissions::from_mode(0o600)).unwrap();
        cfg.apply_asr_file(Some(&dir)).unwrap();
        assert_eq!(cfg.routes()[0].url, "wss://custom.example/plan");
        assert_eq!(cfg.routes()[0].resource_id, "custom.v2");

        // Planned providers report clear errors
        for (provider, label) in [
            ("openai_realtime", "OpenAI Realtime"),
            ("iflytek", "讯飞"),
            ("local_onnx", "本地 ONNX"),
        ] {
            fs::write(&file, json!({"provider": provider}).to_string()).unwrap();
            let err = cfg.apply_asr_file(Some(&dir)).unwrap_err().to_string();
            assert!(err.contains(label), "{provider}: {err}");
        }

        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn payload_two_pass_hotwords_and_context() {
        let p = request_payload(&Config::default());
        assert_eq!(p["request"]["enable_nonstream"], json!(true));
        assert!(p["request"].get("corpus").is_none());

        let cfg = Config {
            hotwords: vec!["Rust".into(), "Wayland".into()],
            context: "我是程序员，中英混说".into(),
            ..Default::default()
        };
        let p = request_payload(&cfg);
        let ctx: Value =
            serde_json::from_str(p["request"]["corpus"]["context"].as_str().unwrap()).unwrap();
        assert_eq!(ctx["hotwords"][1]["word"], "Wayland");
        assert_eq!(ctx["context_data"][0]["text"], "我是程序员，中英混说");
    }

    fn server_frame(payload: &Value, is_last: bool) -> Vec<u8> {
        let flags = FLAG_POS_SEQUENCE | if is_last { FLAG_SERVER_LAST } else { 0 };
        frame(
            MSG_SERVER_FULL_RESPONSE,
            flags,
            SERIALIZATION_JSON,
            7,
            payload.to_string().as_bytes(),
        )
        .unwrap()
    }

    #[test]
    fn parses_partial_last_and_error_frames() {
        let f = server_frame(&json!({"result": {"text": "你好 world"}}), false);
        assert_eq!(parse_frame(&f).unwrap(), (false, "你好 world".into()));

        let f = server_frame(
            &json!({"result": {"text": "", "utterances": [{"text": "a "}, {"text": "b"}]}}),
            true,
        );
        assert_eq!(parse_frame(&f).unwrap(), (true, "a b".into()));

        let mut f = vec![
            0x11,
            MSG_SERVER_ERROR << 4,
            (SERIALIZATION_JSON << 4) | COMPRESSION_GZIP,
            0,
        ];
        let body = gzip(br#"{"message":"bad key"}"#).unwrap();
        f.extend_from_slice(&45000003u32.to_be_bytes());
        f.extend_from_slice(&(body.len() as u32).to_be_bytes());
        f.extend_from_slice(&body);
        let err = parse_frame(&f).unwrap_err().to_string();
        assert!(err.contains("45000003") && err.contains("bad key"));

        assert!(parse_frame(&[0x11, 0x90]).is_err());
    }

    #[tokio::test]
    async fn close_after_partial_is_not_a_polishable_final() {
        check_disconnect(true).await;
        check_disconnect(false).await;
    }

    async fn check_disconnect(graceful: bool) {
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let url = format!("ws://{}", listener.local_addr().unwrap());
        let server = tokio::spawn(async move {
            let (peer, _) = listener.accept().await.unwrap();
            let mut ws = tokio_tungstenite::accept_async(peer).await.unwrap();
            for _ in 0..2 {
                ws.next().await.unwrap().unwrap();
            }
            let frame = server_frame(&json!({"result":{"text":"草稿"}}), false);
            ws.send(Message::Binary(frame.into())).await.unwrap();
            if graceful {
                ws.close(None).await.unwrap();
            }
        });
        let (ws, _) = tokio_tungstenite::connect_async(url).await.unwrap();
        let (tx, rx) = mpsc::unbounded_channel();
        drop(tx);
        let mut draft = String::new();
        let result = stream(ws, &Config::default(), rx, |ev| {
            if let Event::Partial(s) = ev {
                draft = s;
            }
        })
        .await
        .unwrap();
        server.await.unwrap();
        assert_eq!(draft, "草稿");
        assert_eq!(result, None);
    }

    #[test]
    fn last_audio_packet_has_negative_sequence() {
        let f = audio_request(5, &[0, 0], true).unwrap();
        assert_eq!(f[1], (MSG_CLIENT_AUDIO_ONLY << 4) | FLAG_NEG_WITH_SEQUENCE);
        assert_eq!(i32::from_be_bytes(f[4..8].try_into().unwrap()), -5);
    }

    /// Real round trip through the gateway (no microphone).
    /// Run only the speech gateway test with --ignored --exact volc::tests::live_session_round_trip.
    #[test]
    #[ignore]
    fn live_session_round_trip() {
        let cfg = Config {
            ark_api_key: std::env::var("VT_ARK_API_KEY").unwrap_or_default(),
            speech_api_key: std::env::var("VT_SPEECH_API_KEY").unwrap_or_default(),
            ..Default::default()
        };
        let (audio_tx, audio_rx) = mpsc::unbounded_channel();
        // 1.5 s of a 440 Hz tone at 48 kHz.
        let tone: Vec<f32> = (0..72_000)
            .map(|i| (i as f32 / 48_000.0 * 2.0 * std::f32::consts::PI * 440.0).sin() * 0.3)
            .collect();
        audio_tx
            .send(Ok(crate::audio::to_pcm16k(&tone, 48_000)))
            .unwrap();
        drop(audio_tx);
        let rt = tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
            .unwrap();
        let text = rt
            .block_on(async { stream(connect(&cfg).await?, &cfg, audio_rx, |_| {}).await })
            .unwrap();
        eprintln!("final={text:?}");
    }
}
