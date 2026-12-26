# VoiceType 悬浮条皮肤 v1

每个皮肤是一份独立的 UTF-8 JSON 文件。复制 [薄荷夜色](themes/classic.json)、[松石](themes/jade.json) 或 [雾蓝](themes/mist.json) 到 `$XDG_CONFIG_HOME/VoiceType/themes/`（默认 `~/.config/VoiceType/themes/`），修改文件名和 `name`。点击悬浮条齿轮按钮（或右键悬浮条 → 详细设置），进入「外观与皮肤」，单击预览。修改文件后点「重新加载皮肤」。

内置皮肤随程序分发，个人皮肤按文件名识别，同名也不会覆盖内置版本。启动、打开皮肤页和手动重载时读取，不常驻监视目录。只读取该目录下不超过 16 KiB 的普通 `*.json` 文件，跳过符号链接。选中的文件缺失或无效时暂用「薄荷夜色」，修复文件后重新加载即可恢复。

## 能改什么

所有字段必填。逻辑像素随 Qt 的显示缩放生效，颜色写成 `#RRGGBB` 或 `#AARRGGBB`。除边框外，透明度通道至少为 `C0`。要同时检查麦克风图标和停止图标的对比度，以及润色开启与关闭是否易于区分。

| 字段 | 含义与范围 |
| --- | --- |
| `version`、`name` | 数字 `1`；单行名称，最多 24 个 UTF-16 代码单元 |
| `height`、`spacing` | 高度 28–56。28–37 使用紧凑布局，38–56 保留原布局。每个控件额外水平空间 0–8 |
| `radius`、`buttonRadius` | 外框圆角 0 至高度的一半，麦克风按键圆角 0–16 |
| `glyph`、`waveStyle` | 麦克风 `mic` 或声波 `sound`；音量条 `lines` 或点阵 `dots` |
| `background`、`border`、`text` | 底色、边框、状态文字和取消图标 |
| `accent`、`muted` | 待机按键、开启的润色星和音量条；离线按键、拖动点和关闭的润色星 |
| `live`、`ink` | 录音按键底色；按键内的图标颜色 |

以下三行决定控件顺序。用单个空格分隔，每个必选项恰好一次，可在任意位置加一个 `grip` 拖动标记。没有标记也能拖动悬浮条。`idle` 行还支持可选的前台控件 `profile`（当前润色实例/快捷菜单入口）和 `settings`（详细设置齿轮按钮）；旧版自定义皮肤不写这两项仍完全兼容。

| 字段 | 必选项示例 | 显示时机 |
| --- | --- | --- |
| `idle` | `polish mic profile settings` | 待机或离线；有上屏结果时右侧自动追加提示 |
| `recording` | `cancel timer wave mic` | 录音；`mic` 自动变成停止键 |
| `busy` | `cancel label mic` | 转写或润色；普通错误提示会隐藏取消键 |

## 代码边界

- `desktop/ui/skin.cpp` 根据状态生成一份 `BarLayout`，绘制和鼠标命中共用它。皮肤不能指定命令、绑定动作、执行脚本或读取听写内容。
- `desktop/ui/skin_store.cpp` 负责发现皮肤。双端悬浮条使用只读的 `SkinStore`，不生成预览。设置页的 `SkinPicker` 用固定时间和模拟音量绘制预览，只发送选择信号；设置窗口写盘失败时恢复原选择。设置窗口与快捷设置浮层共用独立的明暗中性主题，与悬浮条皮肤解耦。
- `linux/bar/bar.cpp` 通过 D-Bus 控制插件，`windows/win_bar.cpp` 直接调用会话控制器。两端用各自的无焦点窗口承载 `desktop/ui/quick_menu_panel.cpp`，新增皮肤无需修改宿主。超出 v1 的新控件或绘制方式需要扩展渲染器和 `tests/desktop/test_skins.cpp`，不按皮肤名称在控制逻辑里加分支。
