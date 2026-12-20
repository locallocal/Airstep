# 通用桌面输入与验收

原生端开启监听后，对着不含隐私的空白表单试说「在项目名称输入框中输入海洋 42」。目标已经获得焦点时，也可以说「在当前输入框输入海洋 42」。这两句话只是用法示例。动作由视觉模型结合转写、当前画面、焦点类型和历史选择。没有可用的视觉模型时停止。

## 一次输入如何执行

1. [决策层](../airstep/computer.py)每次只接受一个动作。模型可返回 `focus 500,477` 这样的坐标，坐标原点在截图左上角，两轴均为 0 到 999。系统只允许聚焦该位置的文本控件，不能用这个动作任意点击。焦点已确定时可以直接请求 `type`。
2. 宿主核对前台窗口、控件身份、可编辑性、选区和内容。输入等待最终转写，只接受用户原话中的可打印单行片段，最多 256 个字符。普通字段禁止覆盖非空选区，禁止自动发送回车。敏感内容和可识别的密码框、终端会被拦截。识别不可能覆盖所有自绘控件。
3. 写入后在本机比较预期全文。控件值只用于本地校验，不作为额外文字发送给模型。屏幕图像和用户转写仍可能包含这些内容，分享前请清理敏感信息。不能验证时停止，不重新发送可能已生效的动作。
4. 读取新画面，再由模型决定是否完成或执行下一步。仅在系统确认过焦点或输入、目标仍匹配且取得新帧时，允许新图和旧图像素相同。旧帧不能复用。鼠标移动、点击、拖动、滚轮本身均不取消动作，键盘输入或主动停止会中断后续动作。已经写入的内容不会自动撤回。

普通文本输入不依赖应用名、网站或搜索模板。Mac 上，前台浏览器的原生地址栏可直接替换旧内容，无需预先全选或特定工具栏层级。应用通过系统的网页链接处理程序、控件属性、窗口和父节点识别地址栏，排除网页内的输入框和弹窗。优先整体写入，必要时由执行器主动全选。写入后只允许模型提交同一地址栏内刚刚回读一致的查询词。自动补全导致内容不同仍会阻止提交。普通表单没有此权限。删除仍走原有确认流程。

## Mac 全屏流和应用切换

启动仍暂停。手动开启监听后，旧配置中的聚焦应用选项不再使用。系统在当前显示器上用 ScreenCaptureKit 采集全屏，排除 Airstep 和建立过滤器时已识别的系统密码、钥匙串应用。通知和其他窗口仍可能进入画面。外发转写、画面和原声的开关保留。实时服务按各自频率接收变化帧，勾选「只发送决策图」会关闭后台送图。普通视觉模型仍按步骤接收图片。

- 已经全屏的前台应用可直接使用当前画面和焦点，无需退回桌面、退出全屏或选择窗口。切换空间时若刚好说完指令而新帧还没到，最多等待 1.5 秒，期间再次切换空间、应用或显示器则取消。
- 可试说「查看 Safari 和备忘录两个全屏应用」。模型用 `switch` 按用户说出的应用名依次切换到已运行的应用。应用名不唯一时不执行。已在前台的应用保留当前窗口。同一应用有多个全屏窗口时，按应用名切换不能指定其中的某个窗口。当前实现按顺序观察一个显示器上的可见空间，不同时采集多个隐藏空间。
- 捕获流保留最新完整帧。切换应用或空间时清除旧帧，丢弃仍在编码的上一空间画面。动画不重置核验等待时间。在同一窗口内，背景变化不影响已绑定的文字输入，目标位置发生变化时允许模型重新看图，最多两次。跨窗口误输入、目标丢失和主动停止仍受保护。
- 验收覆盖实际 AppKit 设置页、模拟鼠标与键盘事件、合成视频帧、脚本模型切换两个应用。真实的多空间切换和语音输入仍需用户开启监听并在非敏感桌面体验。可离线运行 `python3 -B desktop/tests/check_frames.py` 检查连续动画、空间切换和只发送决策图。

## 平台能力和限制

| 平台 | 实现与时延控制 | 使用条件和边界 |
| --- | --- | --- |
| [macOS](../desktop/src/input.h) | AX 命中测试、聚焦、写入选中文字或在安全条件下设置值。监听辅助功能通知，辅以 16 毫秒轮询。收到回读后等待新帧，静止画面约 25 毫秒后尝试主动取图 | 语音控制需 macOS 14+、支持图像的模型、麦克风、语音识别、录屏、辅助功能和输入监控。只有明确不支持直接写入时才考虑 Quartz 短文本输入，限 20 个 UTF-16 单元。长文本的粘贴回退默认关闭 |
| [Windows](../airstep/windows_input.py) | 同一任务复用 Windows PowerShell 进程截图及查询 UI Automation。空框可用 [ValuePattern](https://learn.microsoft.com/en-us/dotnet/framework/ui-automation/add-content-to-a-text-box-using-ui-automation) 写入。能证明光标位置时可用 [Unicode 键盘事件](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-keybdinput)，按本进程标记排除自身事件 | 主显示器、Windows PowerShell、桌面 .NET UI Automation、pynput、System.Speech。无法核对选区、受保护或更高权限的窗口会失败。未实现通用表单提交 |
| [Linux](../airstep/linux_input.py) | X11 根窗口截图，按任务复用 GTK 截图进程。用窗口进程号和 AT-SPI 活动窗口绑定控件，核对光标，用 [EditableText.insert_text](https://gnome.pages.gitlab.gnome.org/at-spi2-core/libatspi/method.EditableText.insert_text.html) 写入 | X11、GTK 3、pynput、python-xlib、PyGObject 和 Atspi 2.0、自带辅助功能服务。语音还需 arecord 和已有本机转写服务。缺少 AT-SPI 时停止文本输入。Wayland 未实现 |

Mac 可选环境变量 `AIRSTEP_EMPTY_CLIPBOARD=1` 只允许在系统剪贴板为空时使用长文本粘贴。写入临时标记后，只有变化计数未变才清理。第三方剪贴板历史可能保留内容，测试时强制关闭此选项。Windows 和 Linux 不使用剪贴板。

长文档、富文本、自绘或远程画布、隐藏辅助功能树、第三方输入法、焦点自动跳转和多个同进程窗口都需要额外验证。Windows 和 Linux 在写入前复核原控件。其他建议在画面变化后可请模型重新判断，持续变化仍可能停止。没有做跨应用兼容性保证。

## 本次验收

| 验收标准 | 操作和证据 | 结果 |
| --- | --- | --- |
| 已经全屏的应用中直接输入 | macOS 独立测试窗口收到 `NSWindowDidEnterFullScreen` 后开始，每轮 5 次核对 `AXFullScreen=1` 和前台窗口。单行框输入 `Airstep 测试 42`，多行框输入 `轨道 Orbit 🌍`。聚焦 39.6–41.6 毫秒，写入含回读 16.9–22.1 毫秒，均走 AX。密码框被拒绝 | 真机通过 3/3。控件坐标来自测试窗口，未录音、录屏或请求模型。原始日志仅留在本机 `build/fullscreen-check/round-{1,2,3}.log` |
| 真实单行框聚焦、写入和全文回读 | Apple 芯片 Mac，独立工具通过生产输入路径向另一个测试进程的 NSTextField 输入 `Airstep 测试 42`。三轮聚焦 46.9、45.2、28.3 毫秒，写入含回读 21.7、20.7、19.9 毫秒 | 真机通过 3/3 |
| 真实多行框兼容中文和表情 | 初测两次未识别 NSTextView。修正 AXEnabled 缺失的检查，仅在属性不受支持且选中文字可写时允许。复测写入 `轨道 Orbit 🌍`，聚焦 49.3、28.0、31.7 毫秒，写入含回读 27.5、18.9、17.7 毫秒 | 修复后真机通过 3/3。未测输入换行 |
| 拒绝密码框 | 命中 NSSecureTextField，确认子角色并要求系统拒绝将其识别为可输入目标。没有对密码框派发按键 | 真机通过 3/3 |
| 视觉模型选对控件、返回原话并核对结果 | 真实 Codex CLI 对三张[合成表单](../desktop/tests/scene.m)依次给出 `focus 500,477`、`type Ocean 42` 和输入成功判断。分别约 6748、1886、1756 毫秒。未联网传送真实屏幕或语音 | 模型实测通过，画面为合成，未驱动桌面 |
| 新帧与输入回读联动 | [AppKit 集成测试](../desktop/tests/computer.py)通过 Rust 和 Python 管道，30 轮模拟打开、聚焦、输入、提交，再额外模拟一次普通表单，聚焦前后图像相同，输入后图像更新。另模拟两个全屏应用顺序切换和表单位置变化。156 次有效决策，另丢弃一次过时建议。30 轮到首次派发 P50 2.57 毫秒，P95 175.66 毫秒 | 模拟通过。未测真实模型或浏览器时延 |
| 中断、目标变更、用户原文、重复动作、进程生命周期 | [自动化测试](../tests/test_input_engine.py)覆盖异常坐标、旧帧、接管、失焦、敏感控件、模拟 Windows 输入标记和 Linux UTF-8 插入。全套 Python 122 项、Rust 15 项通过。AppKit 25 项检查通过，含无窗口选择器、换空间后等待新帧及再次切换时取消。禁用真实录音和截图 | 本机技术测试与模拟通过 |
| Mac 构建与签名 | 离线 release 构建、本地临时签名、严格签名检查，逐字节核对服务模块和已安装应用，确认二进制已移除全屏选择器 | 本地包通过检查，未公证 |
| Chrome 地址栏聚焦与无预选替换 | 初测 ⌘L 后系统持续报告 Command 按下。修正快捷键松键标记，清除旧状态后，独立 Chrome 空白页通过 ⌘L 聚焦，写入 `Airstep Orbit 42` 再直接替换为 `太空新闻 42`。日志确认替换前未全选，均通过 AX 回读。期间一次切换应用而中止，随后连续三轮通过，替换并回读耗时 26.2、23.2、26.4 毫秒 | macOS 真机通过。未使用现有用户配置，无回车、搜索提交、真实语音或模型。日志仅在本地 `build/address-check/round-{1,2,3,4}.log` 和 `interrupted.log` |
| 真人语音控制真实浏览器或第三方应用 | 需用户开启监听并同意向模型发送真实画面。此次单独验证了模型判断和原生控件，未将两者连接到真实桌面。Quartz 和剪贴板回退均未触发 | 未验证 |
| Windows、Linux 目标平台 | Mac 上执行 Rust 适配器元数据检查和 Python 模拟。需在对应系统编译并运行应用，在空白表单验证聚焦、中文及表情、已有内容的光标插入，以及切窗、按键接管、密码框拒绝 | 目标系统运行、安装包和时延均未验证 |

真机工具只使用自身创建的独立窗口和固定文字，替代正式应用的画面检查。回读到下一帧之间的目标绑定和静态画面补采由编译及模拟检查覆盖。上述真机耗时只计控件操作，样本很小，不代表语音至任务完成时间。

## 复测

在仓库根目录使用已有环境。Mac 的 `desktop/local.sh` 要求项目本地 Rust 工具链。其他系统按[桌面构建说明](rust-desktop.md)使用现有工具链。

```sh
python3 -B -m unittest discover -q
desktop/local.sh test --offline --locked
desktop/local.sh run --offline --locked --features native-test -- --no-mic --no-screen
python3 -B desktop/tests/computer.py
desktop/local.sh build --offline --locked --release
```

Mac 真机验收工具使用单独的应用标识，重建会改变本地签名，已有授权可能失效。以下第一条仅在需要构建工具时运行。在系统设置中自行为该工具确认辅助功能和输入监控后再启动。测试结束后可撤销这两项临时授权。

```sh
python3 -B desktop/tests/build_input_check.py
open -W "build/input-check/Airstep Input Check.app"
cat build/input-check/acceptance.log
```

预期三项预检均为 1，四步依次显示 verified，最后为 PASS。日志保留在本机忽略的 `build/input-check/` 目录。真实模型测试脚本为 [codex_input.py](../desktop/tests/codex_input.py)，需要已登录 Codex CLI、图像发送许可和单独的调用额度授权。它不在默认测试套件中。

测试已进入 macOS 全屏空间的表单时，改用独立工具。仅在本人为这个工具授权后运行第二条命令。

```sh
python3 -B desktop/tests/build_input_check.py --fullscreen
open -W "build/fullscreen-check/Airstep Fullscreen Check.app"
cat build/fullscreen-check/acceptance.log
```

该工具等待系统发出进入全屏的通知，每一步都检查测试进程、前台窗口、全屏标志和所在显示器。控件位置来自测试窗口本身，按生产路径换算为屏幕坐标。无需录屏或麦克风，不能代替语音、真实画面和模型的端到端验收。

## 独立 Chrome 地址栏复测

使用本机已安装的 Google Chrome。构建后需为 Airstep Address Check 临时允许辅助功能和输入监控。工具为 Chrome 创建独立的临时配置并禁用搜索建议、同步和后台联网，浏览器本身仍可能尝试联网。测试只操作该进程的空白窗口，不按回车。测试后移除工具的两项权限。

```sh
python3 -B desktop/tests/build_input_check.py --address
open -W "build/address-check/Airstep Address Check.app"
cat build/address-check/acceptance.log
```

检查日志中三次 verified、`previous text fully selected 0` 以及最后的 PASS。该测试不覆盖真实模型、地址栏自动补全和提交，也不覆盖其他浏览器。
