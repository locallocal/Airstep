# Live models on macOS · 实时音画

[English guide](guide.md) · [中文指南](guide.zh-CN.md)

Experimental macOS integration. In **模型与服务** in the menu bar, choose a service below. Enter the provider key or reuse a saved one. Qwen also needs a Beijing workspace ID. For MiniCPM-o enter a trusted local gateway port instead. Confirm transcript, screen and microphone sharing separately. Apply and listen, then start a request with “Airstep” or “助手”. Right-click the menu bar icon to stop. Output stays silent. Only synthetic peers have been tested. Windows and Linux lack this live capture and transport path.

## 设置和使用

1. 从菜单栏阶梯图标打开“模型与服务”。进入设置会暂停监听。保存只检查配置和本地密钥存取，不会验证远端服务。
2. 选择下表中的选项。云端 API Key 填入安全输入框，留空复用钥匙串中的密钥。选择 MiniCPM-o 时只需端口，Airstep 不启动模型。请确认本机网关、转发和录制设置可信。
3. 分别允许转写、所选范围画面和原声。可选“只发送决策图”来关闭后台变化帧。原声仍含唤醒前最多 0.6 秒的音频，决策图默认只包含鼠标所在显示器上的前台应用，也可切换到整屏。云端服务可能按用量或时间计费。避免在敏感画面上使用。
4. 点击“应用并启动监听”。以“助手”或“Airstep”开头说出任务，例如“助手，打开浏览器”。说“停止”、右击菜单栏图标或按 Control + Option + 句点中断。每次重启都要重新选择服务并确认共享。

| 原生选项与协议 | 所需配置 | 实现和限制 |
| --- | --- | --- |
| [Google Gemini Live](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket) | Gemini API Key，与普通 Gemini 共用 | `gemini-live-1`，手动划分输入轮次，24 kHz PCM 与 JPEG。通过 [阻塞工具调用](https://ai.google.dev/gemini-api/docs/live-tools) 提交建议，收到轮次结束才交给本机判断 |
| [Google Gemini Live Duplex](https://ai.google.dev/gemini-api/docs/live-api/duplex) | 同一 Gemini 密钥，建议先试英语 | `gemini-live-duplex-1`，使用 [Live Interactions](https://ai.google.dev/gemini-api/docs/live-api/live-interactions)，16 kHz，每 100 毫秒一包，最多每秒一帧。低思考级别。静音保活也可能计费 |
| [千问 Qwen3.8 Omni Flash Realtime](https://help.aliyun.com/zh/model-studio/realtime) | 北京地域业务空间 ID 和对应 API Key。与通义千问国际站分开 | `qwen3.8-omni-flash-realtime`，16 kHz，手动提交。每秒最多一张 JPEG，[Base64 上限 256 KB](https://help.aliyun.com/zh/model-studio/client-events)。过大时降低质量，仍超限则停止。后续验证在图像前补充静音 |
| [豆包 Seed Realtime](https://docs.volcengine.com/docs/doubao-voice/seedrealtime?lang=zh) | 已开通服务的火山引擎语音 API Key | Doubao-Seed-Realtime-1.0，协议模型 `1.3.0.0`。16 kHz，每 20 毫秒一包，最多每秒两帧。会话期间用静音补齐间隔 |
| [MiniCPM-o 4.5 本机多模态会话](https://github.com/OpenBMB/MiniCPM-o-Demo/blob/main/docs-app/content/docs/en/realtime-api/chat.md) | 已运行的本机 Realtime Gateway 端口，无 API Key | `ws://127.0.0.1:端口/v1/realtime?mode=chat`，同一任务复用连接，按步骤提交 16 kHz float32 原声、图片和文字，关闭 TTS 和思考 |
| [MiniCPM-o 4.5 本机视频流](https://github.com/OpenBMB/MiniCPM-o-Demo/blob/main/docs-app/content/docs/en/realtime-api/video.md) | 同一本机网关，需支持 `mode=video` | 等待本机目标后初始化，每秒发送一包 float32 音频，可附 JPEG。视频输入无法逐步传入文字，每次决策重建会话，附上执行历史和前后画面。只在文本结束并回到 listen 时接受完整建议，可能比 chat 慢 |
| [OpenAI Realtime](streaming-0.7.md) | OpenAI API Key，与普通 OpenAI 共用 | 保留 `gpt-realtime-2.1` 的 24 kHz PCM、变化帧、逐步决策图和定向取消 |

## 执行边界

桌面指令仍来自设备端转写。实时服务不接收摄像头画面。模型产生的语音不会播放，语音片段、字幕和不完整文本不会被当作桌面动作。Gemini Duplex 和豆包在说话时发送音画，完整转写到达后才提交目标。模型先调用 `get_observation`，Airstep 用工具结果传入目标、已执行步骤和请求编号。模型调用 `propose_step` 后，只有本机提交了下一次观察，才会收到下一步目标。模型没有按顺序调用工具时任务可能超时。

其他模式可在中间转写阶段请求一次受限导航。新增服务在已发出决策后改口时丢弃原连接，避免旧回复串入新任务。请求编号、当前画面、焦点、可执行动作和上一步是否成功仍由原有流程检查。移到废纸篓必须手动确认。停止会取消待处理动作，无法撤回已经送到系统的输入。未实现自动换模型或断线重放。

## 2026-12-17 本地验收

| 验收目标 | 方式与结果 |
| --- | --- |
| 打包版启动与设置 | Apple 芯片 Mac 上离线构建、本地临时签名和校验通过。关闭传感器启动，观察到 42 × 42 图标和设置窗口。窗口列表与内容区尺寸不同，独立窗口复现后分别检查，复测通过 |
| 服务切换、授权和密钥范围 | 实际运行 AppKit 设置页，程序化选择各选项、保存、检查暂停和授权重置。密钥库为内存替身。真实钥匙串未验证 |
| 各选项的传输 | macOS Foundation 真实 WebSocket 连到本机模拟服务器。OpenAI、Google 两种、豆包、千问和 MiniCPM-o chat 每条连接各两次决策，MiniCPM-o video 一次。另用管道模拟视频会话重建和第二步验证。均通过 |
| 取消与安全 | 模拟错误编号、缺失和重复工具调用、中断、服务无回复时停止。合成语音和图片、模拟输入的 30 轮桌面回归通过。不能据此推断真实时延 |
| 真实服务、识别及执行 | **未验证**。需要有权限和额度的各家密钥或运行中的本地网关、用户授权的麦克风、语音识别、屏幕录制和相应操作权限。需逐项实测中文和英语、首步与复核、中途接管及删除确认 |
| Windows、Linux | **未实现这套实时采集和传输，未上机验证**。保留原有桌面功能 |

在已有工具链的 Mac 上，从仓库根目录运行以下离线检查。这里的 `desktop/local.sh` 使用本项目已有 Rust 工具链。没有该目录时可在 `desktop/` 中用已安装的 Cargo 执行对应命令。

```sh
desktop/local.sh test --locked --offline
python3 -B -m unittest discover -q
desktop/local.sh run --locked --offline --features native-test -- --no-mic --no-screen
python3 -B desktop/tests/socket_stream.py
python3 -B desktop/tests/check_frames.py
python3 -B desktop/tests/computer.py
```
