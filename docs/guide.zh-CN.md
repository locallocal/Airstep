# Airstep 使用指南

[首页](../README.zh-CN.md) · [English](guide.md)

Airstep 是面向 macOS、Windows 和 Linux 的桌面助手。原生端接收语音指令，用文字反馈，已移除语音输出。单独启动的 Python 网页端仍可输入文字，默认只预演。

## Rust 桌面端（0.7.0，实验中）

原生桌面通过视觉模型逐步决策。没有能接收图片的模型或可用画面时，打开浏览器、搜索、输入和滚动都不会执行。独立网页端的预演规则不参与原生控制。需要 Python 3.9+。Mac 的全屏采集需要 macOS 14+。

Mac 先从菜单栏 A 退出旧版，再打开 Airstep.app。小图标跟随鼠标或目标控件，点击可穿透。授权后自动监听和采集鼠标所在显示器。用菜单栏 A → 模型与服务选择视觉模型。使用已有 Codex CLI 登录时，需明确允许外发文字和截图，保存后恢复监听。以“助手”开头的指令会将转写和整个显示器画面交给外部服务，可能消耗额度。请避开敏感画面。原生端通过 Codex app-server 保持进程，按任务隔离临时会话，使用转写和按步发送的图片，麦克风原声留在本机。真实调用曾成功，也遇到超时。

**原生设置**可用 `--settings` 直接打开，或从 Mac 菜单栏 A、Windows 托盘展开后的 Ctrl+M、Linux 托盘“模型与服务”进入。设置通过私有管道保存，桌面安装包不包含网页设置资源。保存后需恢复监听，模型与共享选择仅本次运行有效。

**API Key** 可直接在“模型与服务”中填写并保存到 macOS 钥匙串、Windows 凭据管理器或 Linux Secret Service。留空复用，填写新值替换。OpenAI 与 OpenAI Realtime 共用一条，Gemini 与两个 Gemini Live 选项共用一条。千问实时版按北京业务空间分别保存。无需在终端设置 `OPENAI_API_KEY`。重启后仍需选择服务并确认共享。Linux 需要已有的 libsecret 和可用的桌面密钥服务。

Mac 可根据中间转写提前执行一次受限导航。改口会撤销尚未派发的旧建议。输入、提交和删除仍等完整转写。选择[实时模型](live-models.md)并单独同意后，唤醒会向所选服务发送麦克风原声（含最多 0.6 秒前置音频）、转写及连续变化的全屏图片，可能计费。可勾选“只发送决策图”关闭后台送图，仍会发送原声和每步全屏图。尚未实测这些实时模型或真实语音执行。详见[密钥、调度和验收记录](streaming-0.7.md)和[上一版记录](native-streaming.md)。

可试说“助手，打开浏览器，搜索太空新闻”或“助手，打开 example.com”。普通受支持动作无需确认。搜索要求模型逐步操作浏览器，输入和提交受焦点核对限制。仅支持在访达选中一个符合条件的文件后确认移到废纸篓，15 秒内按 Control + Option + 回车或用菜单确认。说“停止”、右键点菜单栏 A 或按 Control + Option + 句点停止。旧版的操作范围和研究见[使用与验收](computer-use.md)和[延迟研究](computer-use.md#延迟研究)。

已有 Rust 和平台工具链时可在项目根目录运行以下命令。追加 `-- --no-mic` 禁用原生语音和 Mac 全屏采集。Mac 语音需要带权限说明的 .app。

```sh
cargo run --manifest-path desktop/Cargo.toml --locked --offline
```

仅在 macOS ARM64 上构建并体验过部分流程。Windows 和 Linux 适配代码尚未在目标系统编译或运行。详见[迁移方案、运行条件与验证记录](rust-desktop.md)。

## 独立网页端的连续对话、文字定位和模型选择

在完整面板点“模型与服务”。默认只启用内置指令。可连接本机 HTTP 服务、已登录的 Codex CLI 或 Claude Code，以及 OpenAI、Anthropic、Gemini、DeepSeek、通义千问国际站、OpenRouter 或自定义 HTTPS 兼容服务。CLI 可能联网，Claude Code 只接收文字，Codex 可另行授权图片。云端文字和截图分别授权。设置仅在当前进程有效，保存会清空上下文并停止共享。真实输入模式必须在启动时选择服务。

- 浏览器语音识别可开启“连续对话”，同意后最多五轮。等待操作确认、停止、切换到后台或识别失败会结束。
- 网页在共享时检测画面变化。启用 Mac Vision 后，可输入“读屏”或“找到 搜索”读取或标记文字。标记只供参考。滚动后 45 秒内可说“再多一点”，重新走安全检查。
- 下面的启动参数会选择相应外部服务。发送开放问题可能计费。请先阅读[数据去向、模型要求与本轮验收](live-assistant.md)。Codex 在合成画面上完成了真实推理，也遇到过超时。Claude Code 和其他云端服务未完成真实调用验证。

```sh
python -m airstep --open --provider codex
python -m airstep --open --provider claude
python -m airstep --open --provider custom --model MODEL_ID
```

## 从项目目录启动

只需已有的 Python 3.9+ 和桌面浏览器，推荐 Python 3.12。预演不需要安装依赖、系统授权或 API 密钥。

```sh
python -m airstep demo
python -m airstep doctor
python -m airstep --open
```

macOS 和 Linux 可用 `python3`，Windows 可用 `py -3`。当前开发机可直接运行 `.venv/bin/python -m airstep --open`。去掉 `--open` 可以自行打开终端给出的临时链接。链接含本次进程的随机令牌，请勿转发。按 Ctrl+C 关闭服务。

1. 先输入“现在几点了”，试试“向下滚动；press tab”。面板会显示计划。
2. 如需语音输入，先阅读右侧数据去向。点击麦克风，确认后说一句话。浏览器只在收到最终转写后提交，听到中间转写的停止词也会取消。使用本机转写时，点第二次结束录音，最长 20 秒。
3. 如需视觉输入，点击“选择共享窗口”。选择不含隐私的测试窗口。提问时获取一帧，最长边 1280 像素。无视觉模型时可报告尺寸和变化，Mac 桌面版另可识别文字。点击“停止共享”结束捕获。
4. 页面内点“停止”或按 Esc，取消本轮、停止录音并关闭共享。页面聚焦时一秒内连按两次 Esc 锁定面板，点“清空对话”恢复。停止不撤回已发送的数据或输入事件。

**授权边界**　语音输入需要麦克风，屏幕共享需要浏览器及系统允许。可选真实模式可能需要辅助功能和输入监控。可先拒绝权限，继续使用文本预演。项目不会自动安装软件、修改权限或配置模型凭据。

## 本地指令

| 用法 | 范围 |
|---|---|
| 你好、现在几点了、停止 | 无模型也能回应或中断 |
| 向下滚动、向上滚动、`scroll -3` | 正数向上，负数向下，幅度 1 到 5，实际距离随平台变化 |
| 下一页、上一页、`press tab` | 允许 tab、up、down、left、right、page_up、page_down |
| 点击、`click` | 单击当前指针所在位置 |
| `click 120 60` | 仅预演，坐标相对于缩放后图像左上角，须有画面 |
| `type Hello`、`输入 你好` | 仅预演单行文本，摘要只显示字符数 |
| `scroll -2; press tab` | 分号分隔，最多六步，只预演，任意一步无效则拒绝整组 |

## 可选的自由对话、视觉规划和语音转写

默认使用规则和简短回答。**自由多轮问答需要接入模型**。本节介绍本机 HTTP 接口。下面的端口与模型名仅作示例，按现有服务替换，不会下载或启动模型。两类服务可任选一种或组合使用。

```sh
python -m airstep --open --model-port 8080 --model my-vision-model
python -m airstep --open --stt-port 8081 --stt-model whisper-1
```

- 对话使用 `http://127.0.0.1:<端口>/v1/chat/completions`。开放问题带最近四轮模型对话，开启共享时附当前 JPEG。服务需要返回兼容的 `choices[0].message.content`，内容为 JSON 字符串，如 `{"reply":"建议向下滚动。","steps":["scroll -3"]}`。有画面时需要支持图片的模型。默认仅预演模型建议。
- 语音转写使用 `/v1/audio/transcriptions`，multipart 字段为 `model` 和 `file`。服务应支持当前浏览器录制的 WebM、MP4 或 Ogg，返回 `{"text":"向下滚动"}`。未指定端口时使用浏览器识别，支持情况因浏览器而异。
- 本机 HTTP 适配器不带凭据，不跟随重定向。只连接你信任的本机服务。服务自身可能保存或转发数据。
- **浏览器语音可能联网**。[SpeechRecognition](https://developer.mozilla.org/en-US/docs/Web/API/SpeechRecognition) 可能向厂商发送声音。需要严格离线时请用文字或确认离线的本机转写服务。
- Airstep 不主动将对话、录音和截图写入磁盘。页面展示的记录与服务器上下文可用“清空对话”清除。令牌存于该标签页的 sessionStorage。服务只绑定 127.0.0.1，校验 Host、Origin 和令牌。请用单一标签页操作，同一进程共享状态。

## 可选真实输入（实验性）

已获同意的本项目 macOS 虚拟环境内有 pynput 1.8.2。其他环境需先取得安装许可，再在项目虚拟环境中按 `requirements-drive.txt` 准备依赖。使用该环境的 Python 执行 `python -m airstep --drive --open`。不要用管理员权限运行。

单独使用 `--drive` 时，只有直接指定的单步滚动、导航键和当前位置单击可申请真实输入。**确认前请核对目标、焦点和快捷键冲突。** 程序无法识别光标下是否是付款、发送或删除按钮。

1. 在无敏感内容的测试应用中准备目标。提交一条指令，在 30 秒内点“确认这一步”。确认一次只对应一个动作。
2. 在接下来的 15 秒内切换到目标并移动鼠标，松开修饰键，按下并松开 F8。F8 会传给前台应用，若有冲突请取消。保持静止 0.8 秒。
3. 等待期间全局 Esc 取消，按下 F8 后的鼠标活动或其他按键也会撤销待发动作。监听不可用、未观察到移动与确认、超时均不执行。按键和鼠标按钮在发送后立即释放。系统接收输入不代表目标应用已完成任务。

## 自动执行模型计划与视觉验证（实验性）

```sh
python -m airstep --open --tray --drive --auto --model-port 8080 --model my-vision-model
```

模型须能在同一次请求里看两张图片，并按 [验证协议](../airstep/providers.py) 返回 `{"pass":true,"evidence":"可见结果"}`。不需要配置凭据。请对照实际服务替换示例名称与端口。

1. 只共享一个无敏感信息的目标窗口。提出需要模型规划的任务，如“请浏览下一屏并找到目录”。未共享、未启用 `--auto`、包含单击或打字等操作的模型计划都只预演。模型无法自行批准。
2. 核对“自动执行”处的**完整计划**。只允许最多六步滚动和导航键，30 秒内点“确认整份计划”。按前述步骤到目标窗口移动鼠标、松开修饰键并按 F8。一次授权覆盖这一份计划，期间不要操作鼠标键盘。随时按 Esc、移动鼠标或使用托盘停止。
3. 每步发出前核对前台窗口和共享画面，操作后再次取帧。画面未变、目标变化、验证不确定或超时会中止后续步骤，不自动重试。已发出的动作无法回滚。末步还需模型确认任务目标。模型可能误判，最终结果请自行核实。
4. 直接指令若同时共享画面也走前后帧检查。无模型只能提示变化。没有共享时直接指令不附带视觉验证。

**限制**　浏览器共享源和系统前台窗口没有可靠的一一映射，须由使用者确认两者一致。前台窗口 ID 与画面相似度不能证明焦点控件或敏感字段安全。请不要用于支付、密码、发送或删除等场景。Wayland 保持预演。

## 托盘和本地安装候选包

源码运行可加 `--tray`。菜单提供打开面板、停止任务和退出。使用源码时 macOS 需要已有 Swift，Windows 需要 Windows PowerShell 和 WinForms，Linux 需要 GTK 3、指示器库及桌面宿主（部分 X11 桌面可用旧式状态图标）。有没有图标也受桌面设置影响。若托盘不可用，请使用不带 `--tray` 的命令。

以下是**日后取得安装许可后**的方式。三个候选包在本机 `dist/`，不随 Git 提交。它们包含应用代码、页面和对应托盘，默认启动预演。均需已存在的 Python 3.9+ 和浏览器，未捆绑 Python、驱动依赖或模型。没有发布签名、公证或系统安装验收。若系统阻止运行，请使用源码预演，勿绕过安全检查。

| 候选包 | 安装与启动 | 说明 |
|---|---|---|
| Airstep-0.2.0-macOS-universal.pkg | 经授权后在系统安装器打开，完成后从“应用程序”启动 Airstep | macOS 14+，内含 ARM64 和 Intel 托盘。启动器查找 /opt/homebrew/bin、/usr/local/bin 或已具备开发工具的 /usr/bin 下的 python3 |
| Airstep-0.2.0-Windows-x64-Setup.exe | 运行后核对路径，输入 y 确认，从开始菜单启动 Airstep 0.2.0 | 每用户安装到 %LOCALAPPDATA% 下 Airstep 的版本目录，需 py -3 或 python.exe。已有同名目录时停止。没有自动卸载器 |
| airstep_0.2.0_all.deb | Debian 系且具备依赖时，经授权用系统软件安装器打开，完成后运行 `airstep --open` 或从应用菜单启动 | 依赖系统 Python 和 GTK 3。应用菜单默认带托盘；非 Debian 发行版用源码 |

本地构建使用 `python packaging/build.py`，可单选 `mac`、`windows` 或 `linux`。完整构建机需有 macOS 开发工具、Swift、Go 和 Python。Windows 交叉编译禁用模块代理和工具链下载。校验用 `python packaging/check.py` 和 `dist/SHA256SUMS`。检查脚本仅在 macOS 上解包、运行托盘回调自检并核对文件，不调用安装器。

## 开发与验证

```sh
python -m unittest discover -v
node --check airstep/web/app.js
node tests/browser.mjs
AIRSTEP_SIMULATION=1 node tests/browser.mjs
```

Python 测试仅用标准库。JS 检查需要已有 Node 22+，浏览器集成测试还需要 Chrome。可通过环境变量 `CHROME`、`PYTHON` 指定可执行文件。第二次浏览器测试还模拟规划、验证和键鼠驱动（示例为 POSIX shell 语法）。浏览器测试使用临时目录和模拟媒体，不读取真实屏幕或麦克风。

详见[架构和 Freefall 调研](design.md)及[各平台验证记录与后续计划](validation.md)。
