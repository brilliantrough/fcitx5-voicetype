<!-- user-discipline:start -->
## 用户纪律：强制约束，不是背景记忆

### D-001 改完直接安装并启动，交给用户端到端实测
- 适用：每次按用户需求修改本项目的 Linux 或 Windows 运行代码，除非用户明确要求不部署。
- 必须：验证通过后直接安装到对应测试机并保留现有配置——Linux 经 `scripts/install -y` 安装并确认桌面 Fcitx5 与悬浮条已加载新版；Windows 经 `scripts/install-win.ps1` 安装到 `%LOCALAPPDATA%\Programs\VoiceType\` 并在 Session 1 交互桌面直接启动 `voicetype-win.exe`，确认新版进程已在桌面生效，用户可立即端到端实测。本条即为安装、更新快捷方式及必要时重启对应进程的长期授权。
- 禁止：重复询问是否安装、只交付构建产物或 `dist/` 路径、在 Session 0 假启动 GUI、打断正在进行的听写，或据此擅自发起真实听写和付费请求。
- 失守处理：漏装、未启动或未生效时立即补救并复验；权限不足、桌面锁屏或无法安全重载时，明确报告阻塞和当前运行版本，不得宣称已生效。

### D-002 功能迭代、应用内更新兼容与发版闭环
- 适用：本项目每次功能更新、版本递增或准备发布 GitHub Release。
- 必须：
  1. 开发改动通过 Linux `scripts/check`、Windows `scripts/check-win.ps1`、Unslop 与独立只读复核后，按 D-001 先在双端安装并启动，等待用户完成端到端用户体验测试并确认放行；
  2. 准备发版时同步递增版本号（`Cargo.toml`、`CMakeLists.txt`、`windows/voicetype.manifest` 与 `windows/packaging/installer.iss` 默认值保持一致），确认待推送历史无本机路径、私密配置或凭据泄漏；
  3. 推送 `desktop` 并确认 GitHub Actions CI 全绿后，再基于对应提交打 `vX.Y.Z` Tag 发布 Release，附带全部目标平台安装包（Windows `setup.exe` / `portable.zip`、Linux Ubuntu 26.04 `.tar.gz`）及涵盖全部附件的统一 `SHA256SUMS.txt`；命名与格式必须持续兼容 `UpdateManager::parseGitHubRelease()`、既有 Inno Setup `AppId`、每用户安装路径 `%LOCALAPPDATA%\Programs\VoiceType`、静默原地升级参数及 `config.json` v1 配置保留；
  4. 发布后核查 `gh release view` 与附件校验和，确认应用内更新可正确识别新版。
- 禁止：在用户未确认端到端体验通过前擅自打 Tag 或公开 Release；上传缺少 `SHA256SUMS.txt` 或含 `VT_OFFLINE_FIXTURE` 的发布产物；破坏老版本应用内原地升级与个人配置兼容性。
- 失守处理：发现版本号不一致、缺少校验和、CI 未绿或历史含私密/本机信息时立即停止发版，先修正并重验后再发布；已误发异常产物时立即告知用户并撤回或修复补发。
<!-- user-discipline:end -->

# VoiceType 桌面分支

在 `desktop` 开发。`origin` 是本 Fork，`upstream` 是原项目（若已配置）；同步前核对远端。保留上游 MIT 署名。Roadmap 是计划，不是已发布能力。

## 谁能上屏

- `linux/fcitx5/voicetype.cpp` 管理录音状态、按键和目标输入框。快捷键与悬浮条走同一会话。只有插件能调用 `commitString`，每次至多一次；提交前复核原输入框仍有焦点且非密码或敏感输入。Esc、目标失焦或取消后，迟到的结果不得上屏。
- 结束听写的按键不传给应用。转写或润色未结束时拦截 Enter，防止向终端发送命令。Linux 插件禁止用剪贴板或模拟按键代替提交。
- Windows 伴随端（`windows/`）不安装或修改 Windows TSF 输入法，仅以独立无焦点置顶悬浮条（`WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW` + `WM_MOUSEACTIVATE -> MA_NOACTIVATE`）和进程内 `core_api.h` 运行。允许使用 `SendInput(KEYEVENTF_UNICODE)`（默认）或可选剪贴板安全粘贴（写前校验全格式可完整备份、附加 Win11 禁历史与禁监控标记、关剪贴板后记录序号且仅序号未变时还原）；提交前复核原焦点 HWND、UIA 元素、会话代次、非密码与非高权限（UIPI）窗口，失焦后切回仍作废。
- `linux/bar/bar.cpp` 是可选的 D-Bus 控制端，不拥有录音会话。悬浮条和对比窗口都不取键盘焦点。仅在提交后向 `org.fcitx.VoiceType.Bar` 定向发送 `Delivered`；不广播正文。仅在内存保留最近一条对比，取消不覆盖。关闭悬浮条后快捷键仍应可用。

- 皮肤只用 JSON 描述样式与控件排列。`desktop/ui/skin.cpp` 只接收展示状态，绘制和点击共用一份布局。`skin_store.cpp` 只读加载，`skin_picker.cpp` 发出选择信号，由 `desktop/settings/settings_dialog.cpp` 通过同一配置快照写盘；新增皮肤不改会话、D-Bus 或按键逻辑。格式见 [DESIGN.md](DESIGN.md)。

## 音频、文本与接口

- `src/audio.rs` 管理常驻采集流。待机预录仅留内存，按时间和容量限制在最近 500 ms；触发后才由 `src/volc.rs` 连接语音服务。结束或取消时断开本次音频订阅，下一次不得重放上一段。
- `src/corrections.rs` 在收到非空识别终稿后读取已启用的错词本，提供全部词对并按本地匹配生成兜底文字。错词本只保存用户确认的词对和开关，不保存听写历史，不向语音识别服务发送错词本。仅用户主动打开的独立编辑窗口可取焦。
- `src/lib.rs` 编排会话。仅在开启润色且收到非空识别终稿时调用 `src/polish.rs`；不把草稿、音频、语音密钥或窗口内容送给文本模型。HTTP 请求和插件共用润色时限（默认 15 秒基础时间，终稿每个字符加 50 毫秒，上限 60 秒；可按实例配置 3–120 秒 / 3–300 秒）。默认每次润色只请求一次，仅在显式启用 `auto_retry` 时对超时或接口异常额外重试一次，发送原始识别终稿和原有热词。启用本地纠错时，在同一请求的系统提示词中附上错词本全部词对，不依赖本地命中；停用时不发送词对。模型结果通过检查后直接使用，不强制采纳词对。跳过、超时、请求失败或输出未通过检查时回退到润色前的文字，保留本地纠错；取消不是回退。对比窗口仍显示纠正前的识别原文，并支持事后手动重新润色。
- Rust 与插件的 C ABI 是仓内接口。修改时同步核对 `src/lib.rs`、`include/voicetype/core_api.h`、双端调用点和 `tests/linux/fixture.cpp` 的字段布局、事件值与指针寿命。`vt_session_free` 返回后不得再回调；已排队事件由插件按会话代次过滤。
- 统一配置格式为 `config.json`（`schema_version: 1`）。Windows 端以 `%LOCALAPPDATA%\VoiceType\config.json` 为唯一权威（拒绝重解析点、仅当前用户私有 DACL 原子写）；Linux 端在无 `config.json` 时继续兼容已有 Fcitx5 配置键、快捷键与独立的 `ark.json`/`asr.json`/`polish.enabled`/`corrections.json`，存在 `config.json` 时以它为单一权威且禁止双源混拼。真实凭据、音频和听写正文不得提交到仓库。改变上述边界、配置兼容性、上传范围或计费时机前，由维护者确认影响和迁移方式。

## 改动与验证

统一入口是 Linux [`scripts/check`](README.md#development) 与 Windows [`scripts/check-win.ps1`](README.md#windows-companion)（Session 1 桌面环回验证见 `tests/windows/check_win_desktop.py`）。改动者补对应回归，说明通过、失败和未测路径。Linux 与 Windows 运行代码改动均按 D-001 直接安装并启动；真实采集与付费请求仍须另行授权。

- Rust 行为在所属模块的 `#[cfg(test)]` 中测。按键、焦点、提交次数和回退原因在 `tests/linux/check_input.py` 中测。跨界改动还要用 `scripts/check-input --core` 验证受影响的真实 Rust 会话路径。测试插件缺失时必须停止，不得加载桌面插件替代。
- 静态工具与覆盖范围见 README。`scripts/checks/check_architecture.py` 检查头文件依赖与版本一致性。D-002 中的 Windows 清单由 `windows/voicetype.manifest.in` 在构建目录生成。现有工具无法表达的稳定规则放在 `scripts/checks/check_<主题>.py`。分析源码语法时使用对应语言的解析器；检查应附通过和失败样例，接入统一入口并同步 README。
- 自动检查只断言预设输入和响应下可重复的行为。本地纠错和润色不靠词表计数等启发式规则判断语义是否保留。真实识别和润色的语义、个人习惯、等待体验由用户实测验收，不要求 Agent 在运行时评分，不为此增加模型请求或留存听写正文。
