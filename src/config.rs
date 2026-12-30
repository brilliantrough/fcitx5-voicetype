//! Pick one authority for a session. A broken single file is never a legacy fallback.
use crate::{corrections, volc};
use anyhow::{ensure, Context, Result};
use serde_json::Value;
use std::{
    env, fs,
    path::{Path, PathBuf},
};

pub enum Source {
    Unified(Value),
    #[cfg(unix)]
    Legacy(Option<PathBuf>),
}

fn dir() -> Option<PathBuf> {
    #[cfg(unix)]
    let root = env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .or_else(|| env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")));
    #[cfg(windows)]
    let root = env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute());
    root.map(|d| d.join("VoiceType"))
}

fn not_link(meta: &fs::Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        if meta.file_attributes() & 0x400 != 0 {
            // FILE_ATTRIBUTE_REPARSE_POINT
            return false;
        }
    }
    !meta.is_symlink()
}

#[cfg(unix)]
pub fn read_secure_json(path: &Path) -> Result<Value> {
    read_secure_json_mode(path, false)
}

fn read_secure_json_mode(path: &Path, strict_unified: bool) -> Result<Value> {
    let meta = fs::symlink_metadata(path)?;
    ensure!(
        not_link(&meta) && meta.is_file(),
        "expected regular config file"
    );
    let mut options = fs::File::options();
    options.read(true);
    #[cfg(target_os = "linux")]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.custom_flags(0o400000); // O_NOFOLLOW
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        // Deny concurrent replacement while checking the named DACL and reading.
        options.share_mode(1).custom_flags(0x00200000); // FILE_FLAG_OPEN_REPARSE_POINT
    }
    let file = options.open(path)?;
    let opened = file.metadata()?;
    ensure!(
        not_link(&opened) && opened.is_file(),
        "expected regular config file"
    );
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let mode = opened.permissions().mode();
        if strict_unified {
            ensure!(mode & 0o777 == 0o600, "config.json requires 0600");
        } else {
            ensure!(mode & 0o077 == 0, "config file requires 0600");
        }
    }
    #[cfg(windows)]
    {
        let _ = strict_unified;
        security::check_dacl(path)?;
    }
    Ok(serde_json::from_reader(file)?)
}

impl Source {
    pub fn load() -> Result<Self> {
        Self::at(dir()).context("无法读取 VoiceType 配置")
    }

    fn at(dir: Option<PathBuf>) -> Result<Self> {
        #[cfg(unix)]
        let Some(ref parent) = dir
        else {
            return Ok(Self::Legacy(None));
        };
        #[cfg(windows)]
        let parent = dir.as_ref().context("missing LOCALAPPDATA")?;
        let path = parent.join("config.json");
        #[cfg(windows)]
        for ancestor in parent.ancestors() {
            if ancestor.as_os_str().is_empty() || ancestor.parent().is_none() {
                continue;
            }
            let m = fs::symlink_metadata(ancestor).context("cannot inspect config.json")?;
            ensure!(not_link(&m), "config.json path must not be a link");
        }
        for entry in [path.parent().unwrap(), path.as_path()] {
            match fs::symlink_metadata(entry) {
                Ok(m) => ensure!(not_link(&m), "config.json path must not be a link"),
                #[cfg(unix)]
                Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(Self::Legacy(dir)),
                Err(e) => return Err(e).context("cannot inspect config.json"),
            }
        }
        #[cfg(windows)]
        security::check_dacl(parent)?;
        Self::parse(read_secure_json_mode(&path, true).context("invalid config.json")?)
    }

    fn parse(doc: Value) -> Result<Self> {
        ensure!(
            doc["schema_version"].as_u64() == Some(1),
            "unsupported config.json schema_version"
        );
        for section in ["general", "asr", "polish", "corrections", "ui"] {
            ensure!(
                doc.get(section).is_none_or(Value::is_object),
                "invalid config.json {section}"
            );
        }
        let general = &doc["general"];
        let asr = &doc["asr"];
        let polish = &doc["polish"];
        let book = &doc["corrections"];
        for section in [polish, book] {
            ensure!(
                section.get("enabled").is_none_or(Value::is_boolean),
                "invalid enabled flag"
            );
        }
        strings(
            general,
            &["hotkey", "audio_device", "injection_mode", "context"],
        )?;
        ensure!(
            general.get("audio_pre_roll").is_none_or(Value::is_boolean),
            "invalid audio_pre_roll"
        );
        if let Some(words) = general.get("hotwords") {
            ensure!(
                words
                    .as_array()
                    .is_some_and(|w| w.iter().all(Value::is_string)),
                "invalid hotwords"
            );
        }
        strings(&doc["ui"], &["skin", "settings_theme", "preview_position"])?;
        strings(asr, &["provider"])?;
        for key in ["volcengine", "openai_realtime", "iflytek", "local_onnx"] {
            ensure!(
                asr.get(key).is_none_or(Value::is_object),
                "invalid ASR preset"
            );
        }
        strings(
            &asr["volcengine"],
            &[
                "ark_api_key",
                "speech_api_key",
                "plan_url",
                "speech_url",
                "resource_v2",
                "resource_v1",
            ],
        )?;
        strings(
            &asr["openai_realtime"],
            &["endpoint", "api_key", "model", "language"],
        )?;
        strings(
            &asr["iflytek"],
            &["endpoint", "app_id", "api_key", "api_secret", "language"],
        )?;
        strings(&asr["local_onnx"], &["model_dir", "architecture", "device"])?;
        ensure!(
            asr["local_onnx"].get("threads").is_none_or(Value::is_u64),
            "invalid threads"
        );
        strings(polish, &["active_profile"])?;
        ensure!(
            polish.get("auto_retry").is_none_or(Value::is_boolean),
            "invalid polish auto_retry"
        );
        if let Some(profiles) = polish.get("profiles") {
            for profile in profiles.as_array().context("invalid polish profiles")? {
                ensure!(profile.is_object(), "invalid polish profile");
                strings(
                    profile,
                    &[
                        "id",
                        "name",
                        "protocol",
                        "base_url",
                        "api_key",
                        "model",
                        "thinking",
                        "reasoning_effort",
                        "system_prompt",
                    ],
                )?;
                for key in [
                    "thinking_budget",
                    "max_tokens",
                    "timeout_base_sec",
                    "timeout_max_sec",
                ] {
                    ensure!(
                        profile.get(key).is_none_or(Value::is_u64),
                        "invalid polish {key}"
                    );
                }
            }
        }
        if let Some(words) = book.get("words") {
            ensure!(
                words
                    .as_object()
                    .is_some_and(|w| w.values().all(Value::is_string)),
                "invalid corrections"
            );
        }
        Ok(Self::Unified(doc))
    }

    pub fn asr(&self, fallback: volc::Config) -> Result<volc::Config> {
        match self {
            #[cfg(unix)]
            Self::Legacy(dir) => {
                let mut cfg = fallback;
                cfg.apply_asr_file(dir.as_deref())?;
                Ok(cfg)
            }
            Self::Unified(doc) => {
                let general = &doc["general"];
                let volc = &doc["asr"]["volcengine"];
                let text = |v: &Value| v.as_str().unwrap_or_default().trim().to_owned();
                drop(fallback);
                let mut cfg = volc::Config {
                    ark_api_key: text(&volc["ark_api_key"]),
                    speech_api_key: text(&volc["speech_api_key"]),
                    hotwords: general["hotwords"]
                        .as_array()
                        .into_iter()
                        .flatten()
                        .map(text)
                        .filter(|s| !s.is_empty())
                        .collect(),
                    context: text(&general["context"]),
                    ..Default::default()
                };
                cfg.apply_asr(&doc["asr"])?;
                Ok(cfg)
            }
        }
    }

    pub fn polish_enabled(&self) -> bool {
        match self {
            Self::Unified(doc) => doc["polish"]["enabled"] == true,
            #[cfg(unix)]
            Self::Legacy(dir) => dir
                .as_ref()
                .is_some_and(|d| d.join("polish.enabled").is_file()),
        }
    }

    pub fn polish(&self) -> Result<Value> {
        match self {
            Self::Unified(doc) => {
                ensure!(
                    doc["polish"]["profiles"].is_array(),
                    "missing polish profiles"
                );
                Ok(doc["polish"].clone())
            }
            #[cfg(unix)]
            Self::Legacy(dir) => read_secure_json(
                &dir.as_ref()
                    .context("missing config directory")?
                    .join("ark.json"),
            ),
        }
    }

    pub fn corrections(&self, raw: &str) -> corrections::Corrections {
        match self {
            Self::Unified(doc) => corrections::parse(doc["corrections"].clone(), raw),
            #[cfg(unix)]
            Self::Legacy(dir) => dir.as_ref().and_then(|d| corrections::load(d, raw)),
        }
        .unwrap_or_default()
    }
}

fn strings(section: &Value, keys: &[&str]) -> Result<()> {
    for key in keys {
        ensure!(
            section.get(*key).is_none_or(Value::is_string),
            "invalid config.json {key}"
        );
    }
    Ok(())
}

#[cfg(windows)]
mod security {
    use super::*;
    use std::{
        ffi::c_void,
        os::windows::{
            ffi::OsStrExt,
            io::{AsRawHandle, FromRawHandle, OwnedHandle},
        },
        ptr::null_mut,
    };
    type Ptr = *mut c_void;

    #[link(name = "kernel32")]
    extern "system" {
        fn GetCurrentProcess() -> Ptr;
        fn LocalFree(mem: Ptr) -> Ptr;
    }
    #[link(name = "advapi32")]
    extern "system" {
        fn OpenProcessToken(process: Ptr, access: u32, token: *mut Ptr) -> i32;
        fn GetTokenInformation(
            token: Ptr,
            class: u32,
            info: Ptr,
            len: u32,
            needed: *mut u32,
        ) -> i32;
        fn GetNamedSecurityInfoW(
            name: *const u16,
            kind: u32,
            info: u32,
            owner: *mut Ptr,
            group: *mut Ptr,
            dacl: *mut Ptr,
            sacl: *mut Ptr,
            sd: *mut Ptr,
        ) -> u32;
        fn GetAce(acl: Ptr, index: u32, ace: *mut Ptr) -> i32;
        fn IsValidAcl(acl: Ptr) -> i32;
        fn EqualSid(left: Ptr, right: Ptr) -> i32;
        fn GetSecurityDescriptorControl(sd: Ptr, control: *mut u16, revision: *mut u32) -> i32;
    }
    struct Descriptor(Ptr);
    impl Drop for Descriptor {
        fn drop(&mut self) {
            unsafe {
                LocalFree(self.0);
            }
        }
    }

    pub(super) fn check_dacl(path: &Path) -> Result<()> {
        const OWNER_AND_DACL: u32 = 1 | 4;
        const SE_DACL_PROTECTED: u16 = 0x1000;
        const FILE_ALL_ACCESS: u32 = 0x001f_01ff;
        let name: Vec<_> = path.as_os_str().encode_wide().chain([0]).collect();
        unsafe {
            let mut token = null_mut();
            ensure!(
                OpenProcessToken(GetCurrentProcess(), 8, &mut token) != 0,
                "TOKEN_QUERY failed"
            );
            let token = OwnedHandle::from_raw_handle(token);
            // TOKEN_USER starts with SID_AND_ATTRIBUTES. Reserve space for SECURITY_MAX_SID_SIZE.
            let mut user = [0usize; 32];
            let mut size = 0;
            ensure!(
                GetTokenInformation(
                    token.as_raw_handle(),
                    1,
                    user.as_mut_ptr().cast(),
                    std::mem::size_of_val(&user) as u32,
                    &mut size
                ) != 0,
                "TokenUser failed"
            );
            let mut owner_sid = null_mut();
            let mut acl = null_mut();
            let mut sd = Descriptor(null_mut());
            ensure!(
                GetNamedSecurityInfoW(
                    name.as_ptr(),
                    1,
                    OWNER_AND_DACL,
                    &mut owner_sid,
                    null_mut(),
                    &mut acl,
                    null_mut(),
                    &mut sd.0
                ) == 0,
                "cannot read config.json DACL"
            );
            let mut control = 0u16;
            let mut revision = 0u32;
            ensure!(
                !owner_sid.is_null()
                    && EqualSid(owner_sid, user[0] as Ptr) != 0
                    && !acl.is_null()
                    && IsValidAcl(acl) != 0
                    && GetSecurityDescriptorControl(sd.0, &mut control, &mut revision) != 0
                    && (control & SE_DACL_PROTECTED) != 0,
                "unsafe config.json DACL"
            );
            // ACL.AceCount is a WORD at offset 4. Match win_secfile: single owner ACE only.
            let count = *acl.cast::<u16>().add(2);
            ensure!(count == 1, "unsafe config.json DACL");
            let mut ace = null_mut();
            ensure!(GetAce(acl, 0, &mut ace) != 0, "unsupported config.json ACE");
            let ace_type = *ace.cast::<u8>();
            let ace_flags = *ace.cast::<u8>().add(1);
            let mask = *ace.cast::<u32>().add(1);
            let sid = ace.byte_add(8);
            ensure!(
                ace_type == 0
                    && ace_flags == 0
                    && mask == FILE_ALL_ACCESS
                    && EqualSid(sid, user[0] as Ptr) != 0,
                "unsafe config.json DACL"
            );
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn v1_is_authoritative_even_for_empty_fields_and_absent_switches() {
        let mut doc = json!({
            "schema_version":1,
            "general":{"hotkey":"F8", "audio_pre_roll":false, "hotwords":[], "context":""},
            "asr":{"volcengine":{"ark_api_key":"", "speech_api_key":"new", "speech_url":"wss://new.local"}},
            "polish":{"active_profile":"a", "profiles":[{"id":"a", "thinking_budget":2048}]},
            "corrections":{"words":{"蓝图":"Blue"}}
        });
        let source = Source::parse(doc.clone()).unwrap();
        let cfg = source
            .asr(volc::Config {
                ark_api_key: "old".into(),
                hotwords: vec!["legacy".into()],
                context: "old".into(),
                ..Default::default()
            })
            .unwrap();
        assert!(cfg.ark_api_key.is_empty() && cfg.context.is_empty() && cfg.hotwords.is_empty());
        assert!(cfg
            .routes()
            .iter()
            .all(|r| r.api_key == "new" && r.url == "wss://new.local"));
        assert_eq!(cfg.routes().len(), 2);
        assert!(!source.polish_enabled());
        assert_eq!(
            source.polish().unwrap()["profiles"][0]["thinking_budget"],
            2048
        );
        assert!(source.corrections("蓝图").hints.is_empty());
        doc["ui"] =
            json!({"skin": "classic", "settings_theme": "auto", "preview_position": "caret"});
        assert!(Source::parse(doc.clone()).is_ok());
        doc["ui"]["preview_position"] = json!(123);
        assert!(Source::parse(doc.clone()).is_err());
        doc["ui"]["preview_position"] = json!("bar");
        doc["polish"]["auto_retry"] = json!(true);
        assert!(Source::parse(doc.clone()).is_ok());
        doc["polish"]["auto_retry"] = json!("true");
        assert!(Source::parse(doc.clone()).is_err());
        doc["polish"]["auto_retry"] = json!(false);
        doc["polish"]["enabled"] = json!("false");
        assert!(Source::parse(doc).is_err());
        for version in [json!(null), json!(2), json!("1")] {
            assert!(Source::parse(json!({"schema_version":version})).is_err());
        }
    }

    #[cfg(unix)]
    #[test]
    fn only_absence_allows_legacy_files() {
        use std::os::unix::fs::{symlink, PermissionsExt};
        let dir = env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        fs::create_dir(&dir).unwrap();
        let load = || Source::at(Some(dir.clone()));
        let write = |name: &str, data: &str| {
            let path = dir.join(name);
            fs::write(&path, data).unwrap();
            fs::set_permissions(path, fs::Permissions::from_mode(0o600)).unwrap();
        };
        write("polish.enabled", "");
        write("ark.json", r#"{"api_key":"old"}"#);
        write(
            "asr.json",
            r#"{"volcengine":{"plan_url":"wss://old.local"}}"#,
        );
        write(
            "corrections.json",
            r#"{"enabled":true,"words":{"旧":"old"}}"#,
        );
        let legacy = load().unwrap();
        assert!(legacy.polish_enabled() && legacy.polish().unwrap()["api_key"] == "old");
        assert_eq!(
            legacy.asr(Default::default()).unwrap().plan_url.as_deref(),
            Some("wss://old.local")
        );
        assert_eq!(legacy.corrections("旧").hints.len(), 1);
        write(
            "config.json",
            r#"{"schema_version":1,"asr":{"volcengine":{"ark_api_key":"new"}}}"#,
        );
        let single = load().unwrap();
        let cfg = single.asr(Default::default()).unwrap();
        assert!(cfg.plan_url.is_none());
        assert_eq!(cfg.routes()[0].api_key, "new");
        assert!(!single.polish_enabled() && single.polish().is_err());
        assert!(single.corrections("旧").hints.is_empty());
        let file = dir.join("config.json");
        for mode in [0o644, 0o700, 0o400] {
            fs::set_permissions(&file, fs::Permissions::from_mode(mode)).unwrap();
            assert!(load().is_err());
        }
        fs::set_permissions(&file, fs::Permissions::from_mode(0o600)).unwrap();
        assert!(load().is_ok());
        for data in ["{", r#"{"schema_version":2}"#] {
            write("config.json", data);
            assert!(load().is_err());
        }
        fs::remove_file(&file).unwrap();
        symlink("missing", &file).unwrap();
        assert!(load().is_err());
        fs::remove_file(file).unwrap();
        symlink(&dir, dir.join("linked")).unwrap();
        assert!(Source::at(Some(dir.join("linked"))).is_err());
        fs::remove_dir_all(dir).unwrap();
    }

    #[cfg(windows)]
    #[test]
    fn windows_private_dacl_and_junction() {
        use std::process::Command;
        let dir = env::temp_dir().join(uuid::Uuid::new_v4().to_string());
        fs::create_dir(&dir).unwrap();
        let load = || Source::at(Some(dir.clone()));
        fs::write(dir.join("ark.json"), "{}").unwrap();
        assert!(load().is_err());
        let file = dir.join("config.json");
        fs::write(&file, r#"{"schema_version":1}"#).unwrap();
        let who = Command::new("whoami")
            .args(["/user", "/fo", "csv", "/nh"])
            .output()
            .unwrap();
        let sid = String::from_utf8_lossy(&who.stdout);
        let sid = sid.trim().rsplit(',').next().unwrap().trim_matches('"');
        let acl = |target: &Path, args: &[&str]| {
            assert!(Command::new("icacls")
                .arg(target)
                .args(args)
                .output()
                .unwrap()
                .status
                .success())
        };
        acl(&dir, &["/setowner", &format!("*{sid}")]);
        acl(&dir, &["/inheritance:r", "/grant:r", &format!("*{sid}:F")]);
        acl(&file, &["/setowner", &format!("*{sid}")]);
        acl(&file, &["/inheritance:r", "/grant:r", &format!("*{sid}:F")]);
        assert!(load().is_ok());
        let link = dir.with_extension("link");
        assert!(Command::new("cmd")
            .args(["/D", "/C", "mklink", "/J"])
            .arg(&link)
            .arg(&dir)
            .output()
            .unwrap()
            .status
            .success());
        assert!(Source::at(Some(link.clone())).is_err());
        fs::remove_dir(link).unwrap();
        acl(&file, &["/grant", "*S-1-5-18:F"]);
        assert!(load().is_err());
        acl(&file, &["/remove:g", "*S-1-5-18"]);
        assert!(load().is_ok());
        acl(&file, &["/grant", "*S-1-1-0:R"]);
        assert!(load().is_err());
        fs::remove_dir_all(dir).unwrap();
    }
}
