# fcitx5-voicetype

## KDE Wayland 桌面分支

这是 [peter209393/fcitx5-voicetype](https://github.com/peter209393/fcitx5-voicetype) 的桌面版 Fork，沿用 [MIT 许可](LICENSE)。短按快捷键或点击悬浮麦克风开始听写，长按则松手结束。豆包在线识别语音，Fcitx5 把文字送到当前输入框，不模拟按键，也不占用剪贴板。

`desktop` 是默认开发分支。Kubuntu 用户可用 [scripts/install](#install) 安装插件和悬浮条，再按 [Configure](#configure) 配置语音密钥。配置语音密钥后，插件会常驻采集最近 500 ms 的音频，待机不上传。

### Roadmap

桌面分支进入日常维护，以实际使用反馈和兼容性修复为主。

- [安装、升级与迁移 #1](https://github.com/brilliantrough/fcitx5-voicetype/issues/1)：已有[安装、回滚、卸载和换机工具](#install)，面向 Kubuntu 26.04 的单用户桌面。
- [个人错词本 #2](https://github.com/brilliantrough/fcitx5-voicetype/issues/2)：已支持[从听写对比添加词对、本地纠正和单次润色](#个人错词本)。
- [长语音停顿预润色 #3](https://github.com/brilliantrough/fcitx5-voicetype/issues/3)：暂缓。当前只在终稿后请求一次，不提前上传草稿。若长语音等待仍影响使用，再比较延迟、回退率与费用。

### 悬浮条皮肤

待机时右键悬浮条，点「皮肤」。每行从左到右预览待机和录音状态，单击整行立即切换，重启后沿用上次选择。默认「薄荷夜色」保留原有布局；「雾蓝」用蓝色声波键和点阵音量条；「松石」把润色星放在左边，录音时左边是取消键。

要添加皮肤，在仓库根目录执行以下命令，再按[皮肤格式](DESIGN.md)修改副本。回到皮肤页点「重新加载」即可，不用重启悬浮条或输入法。文件无效或已删除时回到默认皮肤。

```sh
dir="${XDG_CONFIG_HOME:-$HOME/.config}/VoiceType/themes"
mkdir -p "$dir"
cp -n themes/mist.json "$dir/my-theme.json"
```

### 个人错词本

待机时右键单击悬浮条，在「语音识别原文」里拖选错词，点击「错词本」，填写正确写法并保存。也可以不选词，直接打开错词本添加、双击修改或删除词条。取消勾选「启用本地纠错」并保存即可停用。每种错法填一行，下次听写生效，无需重启。手动编辑文件时，如果两条错词仅大小写不同，或某条错词与正确写法完全相同，整本都不会生效。

错词本只匹配语音识别终稿，不改录音中的临时文字。英文错词忽略 ASCII 大小写，不匹配更长英文单词中的片段。同一位置优先匹配长词，纠正后的词不再重复替换。引号内的原话、明显在讨论错字的分句、常见命令和路径会尽量保留。规则不能理解所有语境，容易歧义的词建议连同前后文一起添加。

词对和开关保存在 `~/.config/VoiceType/corrections.json`，不记录听写历史，也不把词表加到语音识别服务的热词里。关闭 AI 润色时，直接使用本地纠错结果。

同时开启 AI 润色和本地纠错时，**每次润色都会把错词本里的全部词对发给方舟文本模型**，包括本次没有说到的词。识别原文和原有热词仍随同一次请求发送。例如，登记“欧盆扣得 → OpenCode”后，即使这次识别成“欧盆扣”，模型也能参考这条映射，按语境决定是否纠正。取消勾选“启用本地纠错”并保存后，润色不再附带错词本。通过检查的模型结果直接上屏，不再强制替换。

### 豆包文本润色（可选）

在 `~/.config/VoiceType/ark.json` 中配置火山方舟北京区的 `model` 和 `api_key` 两个 JSON 字符串字段，权限设为 0600。与豆包语音 Key 分开，文字调用另计费。使用支持关闭深度思考的 Chat Completions 模型。

待机时点击悬浮条上的星星。主题强调色表示开启，灰色表示关闭，选择保存在同目录的 `polish.enabled` 标记文件中。开启时只对非空识别终稿请求一次润色，不发送音频、历史、剪贴板或窗口内容给文本模型。豆包语音本身仍在线识别。

“正在润色”时按 F8 或点击麦克风跳过润色；Esc 或 × 取消整次输入。润色时限从 5 秒起算，终稿每个字符增加 20 毫秒，最多 30 秒。例如，250 字可等 10 秒，500 字可等 15 秒。跳过、超时、接口异常或结果未通过检查时，使用润色前的文字，保留本地纠错。只提交一次，不自动发送。模型可能改错指令，请核对后再按 Enter。停顿预润色尚未启用。

润色结束后，悬浮条显示处理结果。时间从收到语音终稿开始计算，不含录音和转写。“原文无需修改”表示模型返回的正文与原文相同，不代表没有错字。“未通过检查”表示输出不完整、正文为空、含控制字符或数字序列发生变化。是否保留原意，请对照原文判断。

待机时右键单击悬浮条，或左键单击短暂显示的结果文字，对比最近一次识别原文和实际上屏文字。再次右键或点“关闭”收起；点“清除”删除。只有成功提交的听写会替换记录；取消不覆盖。两份文字只在悬浮条内存中保留一条，重启悬浮条即清空，不写入历史文件。

### WebDAV 云同步（可选）

在「设置 → 云同步」填写 WebDAV 服务器地址、远端目录（默认 `/VoiceType`）、用户名和应用密码。测试连接只检查服务器，不上传配置。启用后保存，勾选自动同步时，悬浮条启动约 2 秒后和保存设置后都会拉取、合并并按需写回。也可以点「立即同步」保存并关闭设置。听写或编辑设置期间不应用远端配置。Linux 单独打开 `voicetype-bar --settings` 时，保存后最多等待 5 秒，未完成可下次重试。

**云端 `voicetype-sync.json` 和冲突副本是明文 JSON，含语音识别和润色 API 密钥。** 请只使用可信服务器的私人目录。默认要求 HTTPS；显式允许局域网 HTTP 后，回环、私网 IP 和 .local 地址可使用明文传输，网络上的其他人可能读到密码和密钥。

- 同步热词、语境、各语音服务商的参数与凭据、润色实例和错词本词对。Windows 热键、输入方式、预录和预览位置独立保存，Linux 不覆盖这些设置。麦克风、当前服务商、活动实例、润色和纠错开关、本地模型路径与硬件设置、皮肤和主题留在本机。快捷开关不触发同步。
- 本机配置目录的 `webdav.json` 保存账号，`sync_state.json` 保存上次同步基线与状态，两者均不导出。Linux 旧配置首次启用时，先检查旧文件的所有者、类型、格式和编辑期间的变化，要求 `ark.json` 与 `asr.json` 权限为 0600，再一次性生成 `~/.config/VoiceType/config.json`。旧文件保留，Fcitx5 仍管理快捷键和设备。断网或停用同步不会回退到旧文件。
- 设备首次加入时，空白服务商和未填写的内置润色模板不会覆盖另一端已配置的整组参数，Windows 默认值也不会覆盖另一端的自定义设置。建立基线后，主动清空也会同步。双端同时改动同一服务商、润色实例或词条时，按更新时间选择整组配置，时间相同以远端为准。可在「云同步」查看状态和本机 `conflicts/` 最近 20 份备份；远端同名目录也会尝试保存副本。请保持设备时钟准确。服务端未提供强 ETag 时自动暂停推送；仅在确认其他设备没有同时写入时使用「覆盖上传（强制）」。

### 录音与快捷键

保留上游识别服务和配置。触发键由 `[Hotkey]` 决定（例如 `0=F8`，未配置时仍是右 Alt）。

- 配置密钥后，插件加载时即打开麦克风。待机只在内存中循环保留最近 500 ms，KDE 会持续显示麦克风使用中。触发后才连接豆包，先发送预录再发送实时音频；结束或取消后恢复本地缓冲。关闭悬浮条不会停用麦克风，要停采请禁用 Voice Type 插件并重启 Fcitx5。
- 短按（不足 300 ms）或点击麦克风开始连续听写；再按一次、点击停止，或按一个普通键结束。结束键不会传给应用。系统或应用抢先处理的快捷键除外。
- 长按说话，松开结束。按 Esc 或点 × 取消。转写期间拦截回车，等文字上屏后再发送。切换输入框会取消本次录音。
- 在 KDE Wayland 上，安装 Qt 6.5+ 和 LayerShellQt 开发包（Kubuntu：`qt6-base-dev liblayershellqtinterface-dev`），在下方 CMake 配置命令追加 `-DVOICETYPE_BAR=ON`。安装插件、重载输入法后运行 `build/voicetype-bar`。灰色表示插件未连接。
- 按住悬浮条拖动，鼠标越过屏幕边界时悬浮条跟到另一屏。松手后记住显示器和屏内位置，右键对比窗口也在该屏打开。重启时若原显示器不可用，悬浮条会显示在当前可用的屏幕上。
- `scripts/check-input` 用私有会话总线和测试识别结果验证按键、提交及取消，不访问麦克风或云端。桌面控制使用用户会话总线 `org.fcitx.VoiceType`，同一会话的进程可以开始和停止听写。

## 上游说明（默认按键示例）

> 🎙️ **Hold a key, speak, and the text appears at your cursor** — an [fcitx5](https://fcitx-im.org/) addon that streams your voice to 豆包流式语音识别 2.0 (VolcEngine Seed-ASR) and types the result live.

No daemon, no tray icon, no fake keyboard: it is a regular fcitx5 module. Partial results show up as **preedit** while you talk; the final transcript is **committed** when you release the key. Works wherever fcitx5 works (Wayland, X11, any toolkit) and alongside your normal input method (pinyin, keyboard, …).

[![Upstream CI](https://github.com/peter209393/fcitx5-voicetype/actions/workflows/ci.yml/badge.svg)](https://github.com/peter209393/fcitx5-voicetype/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Linux%20%2F%20fcitx5%20%E2%89%A5%205.1-informational)

## Features

- **Push-to-talk**: hold a key (default right Alt), speak, release. Nothing to click, no extra process.
- **Live**: partial results are shown as preedit while you speak and corrected in place; the final two-pass result is committed on release.
- **Accurate on 中英混说**: 豆包流式语音识别 2.0 with punctuation, ITN, hotwords and a free-text context hint.
- **Plays nice with fcitx5**: it is a module, not an engine — pinyin or any other input method stays active; configured from `fcitx5-configtool`.
- **Small**: ~300 lines of C++ and ~700 lines of Rust, one shared object, no runtime dependencies beyond fcitx5 and ALSA.

## How it works

```
hold Alt_R ──► fcitx5 module (C++) ──► Rust core: microphone ──► 豆包 ASR (websocket)
                     ▲                                                   │
                     └──── partial text → preedit, final text → commit ◄─┘
```

- **C++ module** (`linux/fcitx5/voicetype.cpp`): watches the push-to-talk key, shows partials as preedit, commits the final text, exposes the settings to `fcitx5-configtool`.
- **Rust core** (`src/`, ~700 lines, static library): captures the microphone with `cpal`, resamples to 16 kHz, and speaks the VolcEngine v3 streaming protocol (two-pass recognition, punctuation, ITN, hotwords, context).

## Install

### Kubuntu 26.04 桌面版

在 KDE Wayland 的「系统设置 → 键盘 → 虚拟键盘」中选用 Fcitx5。以下命令在仓库根目录运行。首次准备依赖需要管理员权限；首次构建可能联网下载 Cargo 依赖。

```sh
sudo apt install build-essential pkg-config cmake ninja-build extra-cmake-modules cargo \
  libasound2-dev fcitx5 libfcitx5core-dev qt6-base-dev liblayershellqtinterface-dev \
  python3 systemd sudo
./scripts/install                # 构建，显示变更，确认后安装；升级时在新版源码中重跑
./scripts/package-linux.sh       # 打包 Ubuntu/Kubuntu 26.04 预编译包 dist/voicetype-v<ver>-linux-x86_64-ubuntu2604.tar.gz 与 SHA256SUMS.txt
```

也支持从 GitHub Release 下载预编译包离线安装（解压后直接运行 `./install`），或在悬浮条快捷菜单/设置页点击「检查更新」自动校验 `SHA256SUMS.txt` 后原地升级（纯悬浮条更新免提权；插件变动时经 `pkexec` 图形提权并按 KWin 逻辑重载 Fcitx5，保留原有配置和回滚点）。

默认安装插件和悬浮条，首次安装悬浮条时启动它。加 `--autostart` 同时启用登录自启动；不加则保留原设置。加 `--no-bar` 只装插件，已有悬浮条保持原样，不需要 Qt 和 LayerShellQt 开发包。加 `--dry-run` 只构建和预览；`-y` 显示计划后不再询问。**不要用 sudo 运行整个脚本。**

- 系统级：仅替换 `/usr/lib/<架构>/fcitx5/libvoicetype.so` 时使用 sudo。它由整台机器共用，不要在多人共用的安装上直接运行。脚本不接管 dpkg 管理的插件。
- 用户级：安装 `~/.local/share/fcitx5/addon/voicetype.conf`、`~/.local/bin/voicetype-bar` 和 `~/.config/systemd/user/voicetype-bar.service`。**插件描述不是个人配置**，不会覆盖 `~/.config/fcitx5/conf/voicetype.conf`、输入法设置或 `~/.config/VoiceType/`。
- 应用变更时请暂停听写。脚本检查空闲状态，只在必要时通过 KWin 重载 Fcitx5，并核对当前进程实际加载的文件。悬浮条重启会清空最近一次对比。若系统使用其他方式启动 Fcitx5，请用下方手动安装方式。

### 回滚和卸载

```sh
./scripts/install rollback --dry-run   # 预览上一次变更前的文件和服务状态
./scripts/install rollback             # 确认后恢复
./scripts/install uninstall            # 移除受管文件，保留个人配置和备份
```

首次确认会把计划中的同名旧版纳入卸载范围。变更前先备份到 `~/.local/state/voicetype/pending.zip`，验证通过后才替换 `last.zip`。重复安装相同版本不挤掉上一份备份。回滚本身也是一次变更。若中途失败，先预览并执行回滚，恢复中断前的状态；若文件被外部修改，脚本会停止，不要直接删除备份。配置、数据、状态目录分别遵循 `XDG_CONFIG_HOME`、`XDG_DATA_HOME`、`XDG_STATE_HOME`。

### 换机器

```sh
# 旧机器：文件含个人词汇，放在仓库外，私下传输
./scripts/migrate.py export ~/personal.voicetype
# 新机器：建议在首次安装和配置密钥前导入
./scripts/migrate.py import ~/personal.voicetype --dry-run
./scripts/migrate.py import ~/personal.voicetype
./scripts/install --autostart
```

迁移热词、快捷键、错词本、皮肤选择和自定义皮肤。导出文件权限为 0600，不含密钥配置、`ark.json`、润色开关、设备、屏幕位置和自由文本上下文。只导入自己信任的文件。导出不覆盖旧包，导入按文件跳过已存在的配置，不合并；已有配置时请手动核对。新机器需单独配置密钥，按需开启润色。若已在运行，重新登录后检查效果。

### 手动构建

Requirements: `fcitx5` (≥ 5.1) with development headers, `extra-cmake-modules`, `cmake`, `ninja`, `alsa-lib`, a Rust toolchain.

```sh
# Arch
sudo pacman -S --needed fcitx5 extra-cmake-modules cmake ninja alsa-lib rust
# Debian/Ubuntu
sudo apt install libfcitx5core-dev extra-cmake-modules cmake ninja-build libasound2-dev cargo

cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build --strip
fcitx5 -r   # restart fcitx5 to load the addon
```

手动安装的文件以 `build/install_manifest.txt` 为准。卸载时只移除核对过的安装文件，再重新登录。不要删除个人配置。

## Configure

You need one API key: either a 火山方舟 **Agent Plan** key (billed against the plan, model 2.0) or a 豆包语音 console key from [console.volcengine.com/speech](https://console.volcengine.com/speech/app) with 流式语音识别 enabled for your app.

Open **fcitx5-configtool → Addons → Voice Type**, or edit `~/.config/fcitx5/conf/voicetype.conf`:

```ini
# 火山方舟 Agent Plan key: serves 豆包 ASR 2.0 through the plan gateway.
ArkApiKey=ark-...
# Or a 豆包语音 console key (2.0 if enabled for the app, else 1.0).
SpeechApiKey=
# Proper nouns / jargon, comma separated. Free-text context for the recognizer.
Hotwords=Rust, Wayland, fcitx5
Context=我是程序员，中英混说
# Substring of the input device name; empty = "pipewire" if present, else default.
AudioDevice=

# Push-to-talk keys (hold to speak). Default: right Alt. Key lists are sections.
[Hotkey]
0=Alt_R
```

Either key works; when both are set the plan gateway is tried first, then the console with model 2.0, then 1.0. Config changes apply on the next utterance (no restart needed when saved from `fcitx5-configtool`).

## Use

1. Focus any text field.
2. **Hold** the hotkey and speak. A 🎙 shows next to the cursor; recognized text appears underlined as you talk.
3. **Release** the key. The final (two-pass corrected) transcript replaces the preedit and is committed.

Errors (no key, no microphone, network) are shown for a few seconds next to the cursor and logged to fcitx5's stderr.

## Development

Rust 核心通过 `include/voicetype/core_api.h` 供双端调用。`desktop/config/` 只依赖 Qt Core，`desktop/ui/`、`desktop/settings/`、`desktop/sync/`、`desktop/updater/` 共享桌面逻辑。安全文件、设置平台钩子和更新启动器分别由 `linux/platform/` 与 `windows/platform/` 实现。

在仓库根目录运行 `scripts/check`。[CI](.github/workflows/ci.yml) 对 `desktop`、`master` 的推送和所有 PR 运行同一命令。除插件构建依赖外，还需要 Qt 6.5+、Qt 6 版 LayerShellQt、Fcitx5、D-Bus 工具、系统 Python 的 GI 和 websockets（含同步服务端）、ShellCheck 和 Pyflakes。Ubuntu 26.04 的包名见 CI。

```sh
cargo fetch --locked   # 首次准备依赖或更新 Cargo.lock 后执行，可能联网
scripts/check          # 离线；不安装，不重启桌面输入法
```

| 检查 | 能发现的问题 |
| --- | --- |
| `python3 -I scripts/checks/check_architecture.py --self-test` | 解析续行、注释和字面量，核对仓内头文件路径，拒绝宏包含、跨目录回退和分层违规（包括 `desktop/config/` 引用 `desktop/sync/`）。检查 Cargo、CMake、Inno Setup 版本和 Windows 清单模板。 |
| `python3 -I scripts/checks/check_assets.py --self-test` | 关键文件缺失或没入库、误收个人配置或录音。比如新增的 `src/*.rs` 完整暂存后通过，只做 `git add -N` 会失败；强制暂存 `ark.json`、`webdav.json`、`sync_state.json`、`voicetype-sync.json` 或 `sync-conflict-*.json` 也会失败。按路径检查，不扫描文件内容；需要 Git 工作区。 |
| ShellCheck、Pyflakes、rustfmt、Clippy、Release 构建 | 脚本、Rust 和 C++ 编译警告、插件链接错误。`build/check` 同时构建插件和悬浮条，不改变常规构建的默认选项。 |
| `tests/desktop/` 离屏测试 | `test_skins` 检查双屏、皮肤与菜单；`test_updater` 检查版本、附件和校验和解析；`test_settings_unified` 检查配置快照与导入导出；`test_webdav_sync` 在本机环回验证三方合并、条件写、超时和并发。Linux 另跑 `test_settings_linux_legacy`，Windows 另跑 `test_win_preview`。 |
| `python3 -I -B -O tests/linux/check_install.py` | 在临时目录验证预览、安装、重复执行、升级、回滚、卸载和配置迁移。模拟提权、桌面重载与服务控制，不操作真实系统。 |
| `cargo test --locked` | 预录、重采样、协议和断连、本地纠错、超时、润色响应格式和数字序列。 |
| `scripts/check-input` | 私有 D-Bus 上的真实 Fcitx5 配合假核心，检查按键拦截、焦点、敏感输入、取消、跳过、超时、回退和提交次数。 |
| `scripts/check-input --core` | 只加载本次 Cargo 报告且带离线标记的 Rust 库，停用采集，只连接本机模拟语音和润色服务。检查跨语言传参、请求次数、全量词对、停用后不发送、原文对比、回退和上屏。 |

**人工验收**：安装后在空白编辑器和终端的空提示符下，口述无害的短词，检查起始音节、Esc 取消、F8 跳过润色后只上屏一次且不执行命令。再在 KDE Wayland 的空白输入框里试用，检查悬浮条和对比窗口是否抢焦点。右键查看识别原文与上屏结果，按自己的表达习惯判断术语、引用、语气和原意是否保留。模拟服务只返回预设结果，不给文本打分，也不要求 Agent 判断真实模型的语义质量。

以下检查各有外部影响，按需单独运行。不要批量运行全部忽略项。`ictest.py` 使用当前桌面的插件与凭据，可能输出听写正文。它默认按右 Alt，也可指定 `Alt_L`。脚本没有 F8 映射，且 `F13` 参数实际发送 F3 的键符号（`0xFFC0`）。使用这两个快捷键时请在空白输入框手动验证。

```sh
cargo test -- --ignored --exact audio::tests::warm_microphone         # 本地真实麦克风，不上传
cargo test -- --ignored --exact volc::tests::live_session_round_trip  # 合成音频，使用 VT_ARK_API_KEY 或 VT_SPEECH_API_KEY，可能计费
cargo test -- --ignored --exact polish::tests::billable_ark_sample    # 固定文本，使用 ark.json，另计费
python3 scripts/ictest.py 4                                          # 真实桌面听写，需说话，可能计费
```

## Troubleshooting

- **Nothing happens when holding the key.** Run `python3 scripts/ictest.py 4` while speaking: it drives the addon through fcitx5's DBus frontend and prints what fcitx5 sends back (`UpdateFormattedPreedit` partials, `CommitString` final). If it prints `press handled = False`, the hotkey did not match: the `[Hotkey]` section must be a list (`0=Alt_R`), not `Hotkey=Alt_R`.
- **Check the log.** Start fcitx5 in a terminal (`fcitx5 -r`) and look for `voicetype: hotkeys …` at startup (config loaded). Errors from the recognizer or microphone are logged with `voicetype:` too.
- **`failed to build input stream: ALSA function 'snd_pcm_hw_params' failed with 'No such file or directory'`** — despite the message this is usually not a parameter problem but PipeWire failing to link the stream. Bisect layer by layer: `arecord -D pipewire -f FLOAT_LE -r 44100 -c 2 -d 1 t.wav` reproduces it below fcitx5, and `pw-record -d 1 t.wav` bypasses the ALSA plugin entirely. If `pw-record` says `no target node available`, WirePlumber has no usable default source: set one with `wpctl set-default <id>` (`wpctl status` lists Sources). If the mic's ports show `not available` (`pactl list sources` — no jack detected), WirePlumber refuses to default to it; pin the node in `~/.asoundrc` instead and point `AudioDevice` at it:
  ```
  pcm.pwmic_raw {
      type pipewire
      capture_node "alsa_input.pci-....analog-stereo"   # node.name, see pw-dump
  }
  pcm.pwmic {
      type plug          # accept any rate/channels, convert for the plugin
      slave.pcm "pwmic_raw"
      hint { show on description "Mic via PipeWire (pinned)" }
  }
  ```
  As a last resort `AudioDevice=sysdefault` captures straight from the hardware (works, but exclusively — no other app can use the mic meanwhile).
- **Isolate the audio layer.** `cargo run --example probe <name-substring>` enumerates input devices, prints which one matches and the negotiated config, and builds a stream exactly like the addon does — no fcitx5 involved. Handy for telling an audio problem apart from an fcitx5 problem.
- **After upgrading fcitx5** rebuild and reinstall the addon, then restart fcitx5 — a running fcitx5 whose libraries were replaced underneath tends to crash on the next restart.

## Windows Companion

Windows 11 端（`windows/`）以独立无焦点置顶悬浮条 + 系统托盘运行（`voicetype-win.exe`），不安装、不修改、不切换系统 TSF 输入法，可与微软拼音、豆包输入法等和平共存。

- **默认热键**：`F8`（避开豆包输入法默认占用的 `Right Alt`），可在设置页自定义单键、单修饰键或组合键（如 `Ctrl+Alt+Space`）。
- **统一配置**：`%LOCALAPPDATA%\VoiceType\config.json`（`schema_version: 1`，拒绝重解析点且仅当前用户私有 DACL 原子写），与 Linux 端共用同一 schema，设置页提供一键导出/导入。
- **采集与注入**：默认按需开麦（保护蓝牙耳机 A2DP 音质），可在设置页开启「常驻预录 500 ms」；默认 `SendInput(KEYEVENTF_UNICODE)` 不碰剪贴板，也可切换「剪贴板安全粘贴」（写前校验全格式可备份、附 Win11 禁历史/禁监控标记，仅在剪贴板序号未变时还原）。
- **应用内更新**：支持启动静默检查与手动检查 GitHub 最新 Release（托盘菜单、悬浮条快捷菜单与设置页「常规与听写 → 版本与更新」）；Windows 端下载前先校验 `SHA256SUMS.txt`，通过后自动原地升级并保留 `config.json`。
- **构建与离线门禁**（需 MSVC x64、Rust MSVC、CMake、Qt 6.5+ Widgets/Network、Python 3.10+ 与 `websockets >= 12`）：

```powershell
cargo fetch --locked                                        # 首次拉取锁定依赖
pwsh -NoProfile -File scripts/check-win.ps1                 # 全量 Windows 离线门禁 + Release 构建
pwsh -NoProfile -File scripts/package-win.ps1               # 打包 dist\ 下的 setup.exe、portable.zip 与 SHA256SUMS.txt（支持 -SignCertPfx / -SignCertThumbprint）
python -B -O tests/windows/check_win_desktop.py build-win-fixture\Release\voicetype-win-fixture.exe  # 需在已解锁 Session 1 桌面运行
```

离线门禁检查两种 EXE 的 `RT_MANIFEST #1` 版本、`PerMonitorV2`、`asInvoker` 与夹具隔离。桌面环回前将 Qt 的 `bin` 加入 `PATH`，确认没有听写，且剪贴板内容可丢弃。T1 检查快捷菜单子按钮单次触发且不抢焦点；T4 会暂时改写剪贴板，遇到非文本格式时拒绝执行。

使用 `pwsh -NoProfile -File scripts/install-win.ps1` 即可将 Release 构建安装至 `%LOCALAPPDATA%\Programs\VoiceType\`、创建开始菜单与桌面快捷方式并在 Session 1 交互桌面直接启动（自动保留 `%LOCALAPPDATA%\VoiceType\config.json`，并拒绝安装含 `VT_OFFLINE_FIXTURE` 的构建）。`scripts/package-win.ps1` 产出同路径每用户 Inno Setup 6 安装包（`PrivilegesRequired=lowest`、免 UAC）与自带 Qt/MSVC 运行时的便携压缩包。

## License

MIT
