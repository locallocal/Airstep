# Airstep 0.6.0 原生设置与实时音画

> 本文保留 0.6.0 的历史验收。新版增加了原生密钥输入，修复了后台首帧未发出的问题。当前行为和限制见 [0.7.0 验收记录](streaming-0.7.md)。

2026-12-16 · macOS ARM64 本地实验构建。尚未完成三平台发布验收。

## 打开设置

从项目根目录启动 Mac 本地构建。第一行直接打开设置，不自动恢复监听。第二行适合检查界面，整个进程都禁用传感器。两种方式选一种。

```sh
build/desktop/Airstep.app/Contents/MacOS/Airstep --settings
build/desktop/Airstep.app/Contents/MacOS/Airstep --settings --no-mic --no-screen
```

| 平台 | 在应用中打开 | 恢复监听 | 实现和条件 |
| --- | --- | --- | --- |
| macOS | 菜单栏 A → 模型与服务 | 菜单栏 A → 恢复监听 | [AppKit](../desktop/src/settings.h)，设备端听写可选普通话或美式英语，整屏采集需 macOS 14+ |
| Windows | 左键托盘图标，按 Ctrl+M | Ctrl+R | [Win32](../desktop/src/windows.rs)，使用 Windows 默认 System.Speech 听写语言 |
| Linux | 托盘 → 模型与服务 | 托盘或 F9 | [GTK 3](../desktop/src/linux.rs)，需要现有 arecord 和本机转写服务，填转写端口及模型名。真实输入限支持的 X11 环境 |

三端都接受 `--settings`。打开设置会暂停监听。选择本机服务时填写支持图片的模型和 127.0.0.1 端口，两项留空可断开模型。选择本机已登录的 Codex CLI 时可留空模型名。外部服务需明确同意发送转写和全屏画面，可能产生费用。自定义服务使用启动环境里的 HTTPS 地址，当前版本可在原生表单中保存密钥。仅支持文本的服务不能驱动原生桌面。

设置经 Rust 和 [Python 私有管道](../airstep/desktop_pipe.py)传递。桌面进程不监听 HTTP 端口，不打开浏览器，不打包网页设置。原项目的独立 Python 网页模式仍可单独启动。保存会停止上一个服务、清空任务并撤销旧请求。当前版本会记住上次应用的模型与共享选择。Mac 语言切换沿用应用偏好设置。取消后保持暂停，应用时可选择启动监听。重启后需手动恢复监听。旧的 `--drive` 模式限制运行时切换服务，普通原生操作无需此参数。

## 音画与模型

[Skydive 的公开介绍](https://openai.com/index/meet-skydive/)描述了持续桌面视频和直接音频输入。[Freefall Live](https://github.com/walidboulanouar/freefall)保持多模态会话并按屏幕变化送帧。Airstep 保留模型决策、权限检查和本地中断。没有按任务词匹配浏览器、目录或搜索流程。没有可用模型时不会执行。

- Mac 在本机识别中间转写，默认无需唤醒。使用唤醒词模式时以“助手”或“Airstep ”开头。较长片段稳定 140 毫秒后可提前询问模型。模型可选择等待，或最多提前执行一次打开常用位置或浏览器、聚焦地址栏或滚动。输入、提交、访问具体网址和文件操作要等最终转写。浏览器地址栏提交仍要求焦点和文字完全匹配。
- 文字变更会丢弃尚未派发的旧建议。提前动作已发出后，只有保留原前缀的完整指令可以继续，并需要新画面核验。改口、超时或失去目标会中止。已完成的动作和已外发的数据无法撤回。说“停止”、右键菜单栏 A 或按 Control + Option + 句点停止。移到废纸篓仍需在 15 秒内手动确认。其余边界见[执行限制](computer-use.md#决策和执行)。
- [Codex](../airstep/codex_session.py)使用现有 CLI 的 app-server。Mac 恢复监听时尝试预热，不附带用户数据。复用本机进程，同一任务共用临时线程，后续每步只附新图。任务切换时取消订阅旧线程。使用只读沙箱，禁用额外工具，推理档位为 `none`。传输走标准输入输出，不写临时 JPEG。这里没有向 Codex 传递连续麦克风 PCM，也不保证其上游网络连接始终在线。
- Mac 的 [OpenAI Realtime](../airstep/realtime.py) 选项需要现有 `OPENAI_API_KEY` 和单独的音频许可。按所选方式触发后发送语音和变化画面。麦克风环形缓冲最多带入唤醒前 0.6 秒。通过 [Foundation WebSocket](../desktop/src/realtime.m) 传输 24 kHz 单声道 PCM16 及变化 JPEG，使用 [Realtime WebSocket](https://developers.openai.com/api/docs/guides/realtime-websocket/) 和 [图片输入事件](https://developers.openai.com/api/docs/guides/realtime-conversations/)。系统本地采集最高 30 帧/秒，变化图最多每秒两张，决策另附最新画面。没有摄像头或系统声音输入。上行是离散图像流，没有连续视频编码。
- Realtime 使用手动提交音频，配合设备端中间或最终转写触发决策。只有完成的文本回复能进入同一动作校验器。仍没有语音输出。帧积压会丢帧，队列满时停止。任务结束停止发送媒体，请求移除本轮上下文，连接空闲约三分钟后退出。断线不重放指令，下一次唤醒可新建连接。这些措施无法控制服务商的数据留存。避免处理私密画面、密码或敏感谈话。
- Windows 和 Linux 仍使用分段语音和逐步截图。尚无 Mac 的实时音画、半句提前执行、随鼠标移动、表单输入和访达删除功能。三个安装形态都仍依赖单独可用的 Python 3.9+。

## 本轮验收

| 项目和通过标准 | 操作与证据 | 结果 |
| --- | --- | --- |
| Mac 图标与设置启动 | [窗口检查](../desktop/tests/windows.m)启动打包的 .app，禁用传感器。正常启动观察到 42 × 42 图标，`--settings` 观察到 552 × 534 原生窗口 | 本机通过 |
| 设置不打开网页、外发需授权、保存能回显 | [AppKit 自动化](../desktop/tests/native.inc)切换 Realtime 与 Codex，点击未授权保存得到拦截，改为本机 fixture 和 19999 端口，保存、重开、核对后取消。另测不绑定端口，包内没有 web 目录 | 真实窗口、程序驱动通过。没有连接该测试端口 |
| 半句执行与纠正 | [本机回环测试](../desktop/tests/computer.py)跑 20 次。首轮在最终转写之前派发模拟导航，耗时 152.27 毫秒，最终文字追加搜索目标，继续核验。另测过期建议、改口中断、迟到转写和删除确认 | 模拟输入、模型和执行器通过。其余 19 轮直接输入终稿，不能用于推断语音速度 |
| 本地执行开销 | 上述 20 轮共 100 次决策，派发中位数 2.74 毫秒，四步加核验中位数 433.0 毫秒 | 合成基准。未计真实听写、网络模型和桌面响应 |
| 麦克风格式和持续传输 | 合成 48 kHz 音频转换为 24 kHz PCM16。[回环 WebSocket](../desktop/tests/socket_stream.py) 在一条真实本机连接传输一段合成音频、三份模拟图像载荷，收两次脚本回复。[协议测试](../tests/test_stream.py)另测清理、断线、停止、不完整回复和线程隔离 | 本地技术测试通过。未接真实 OpenAI Realtime |
| Codex 真实推理 | [合成搜索场景](../desktop/tests/codex_scene.py)通过已有登录，早期一次真实调用依次返回输入、回车、结果核验，约 7.14、2.31、2.42 秒。之后增加预热。复测发现 8 秒排队上限过短，调整后通过会话初始化，但最终样本约 34.28 秒首步超时，无动作 | **最终复测失败**。存在超时，未达到稳定低延迟。合成场景未操作真实浏览器 |
| 真实语音、屏幕、键鼠和删除 | 需要用户自行决定麦克风、语音识别、屏幕录制、辅助功能和输入监控授权，在无敏感内容环境试说并观察 | 未验证。没有更改权限或使用真实桌面调用模型 |
| macOS ARM64 ZIP、PKG | 构建 0.6.0，校验 SHA-256，ZIP 解压比对及本地临时签名检查通过。PKG 构建并校验载荷 | 构建检查通过。未安装、未公证、无正式发布签名 |
| Windows 与 Linux 设置、运行、安装 | Mac 上用 Rust 检查两端适配器类型，Python 测试打包逻辑 | 仅技术检查通过。未在 Windows 或 Linux 编译、运行或验证原生安装包 |
| 回归 | Rust 7 项，两套 Python 环境各 85 项通过。独立网页端模拟测试和本机 Vision 读取合成画面通过 | 本机通过 |

## 离线复测

以下使用已有工具链。应用测试禁用真实传感器和桌面执行。WebSocket 测试只连接本机。

```sh
desktop/local.sh test --locked --offline
python3 -B -m unittest discover
.venv/bin/python -B -m unittest discover
desktop/local.sh run --locked --offline --features native-test -- --no-mic --no-screen
python3 -B desktop/tests/computer.py
python3 -B desktop/tests/socket_stream.py
desktop/local.sh build --locked --offline --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/distribute.py build/rust/target/release/airstep-desktop
clang -fobjc-arc -framework AppKit -framework CoreGraphics desktop/tests/windows.m -o build/windows-check
build/windows-check "$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep"
build/windows-check "$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep" settings
```

以下单独使用已有 Codex 登录，外发合成画面和虚构任务，可能计费。未授权时不要运行。

```sh
AIRSTEP_TIMINGS=1 python3 -B desktop/tests/codex_scene.py --use-existing-codex
```
