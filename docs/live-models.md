# Live models on macOS · 实时音画

[English guide](guide.md) · [中文指南](guide.zh-CN.md)

Experimental macOS integration. In **模型与服务** in the menu bar, choose a service below. Enter the provider key or reuse a saved one. Qwen also needs a Beijing workspace ID. For MiniCPM-o enter a trusted local gateway port instead. Confirm transcript, screen and microphone sharing separately. Apply and listen, then speak directly. Nearby speech can also be transmitted and trigger actions. Wake-word and push-to-talk modes are optional. Right-click the menu bar icon to stop. Output stays silent. On one Mac, the user confirmed that a spoken Mandarin request opened the default browser with Gemini Live after an earlier failed attempt. Repeatability, visual verification and multi-step input remain unverified on a real desktop. Windows and Linux lack this live capture and transport path.

## 设置和使用

1. 从菜单栏阶梯图标打开“模型与服务”。进入设置会暂停监听。保存只检查配置和本地密钥存取，不会验证远端服务。
2. 选择下表中的选项。云端 API Key 填入安全输入框，留空复用钥匙串中的密钥。选择 MiniCPM-o 时只需端口，Airstep 不启动模型。请确认本机网关、转发和录制设置可信。
3. 分别允许转写、全屏画面和原声。可选“只发送决策图”来关闭后台变化帧。原声仍含触发前最多 0.6 秒的音频，决策图包含任务所在显示器当前可见的全屏画面，包括其他应用窗口。云端服务可能按用量或时间计费。避免在敏感画面上使用。
4. 点击“应用并启动监听”。默认直接说“打开浏览器”。周围人声也可能触发操作和外发。需要时可改用“唤醒词”或“按住说话”。说“停止”、右击菜单栏图标或按 Control + Option + 句点中断。重启后保留上次应用的服务和共享选择，手动选择“恢复监听”后才开始采集。

| 原生选项与协议 | 所需配置 | 实现和限制 |
| --- | --- | --- |
| [Google Gemini Live](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket) | Gemini API Key，与普通 Gemini 共用 | `gemini-live-1`，手动划分输入轮次，24 kHz PCM 与 JPEG。通过 [阻塞工具调用](https://ai.google.dev/gemini-api/docs/live-tools) 提交建议，收到轮次结束才交给本机判断 |
| [Google Gemini Live Duplex](https://ai.google.dev/gemini-api/docs/live-api/duplex) | 同一 Gemini 密钥，建议先试英语 | `gemini-live-duplex-1`，使用 [Live Interactions](https://ai.google.dev/gemini-api/docs/live-api/live-interactions)，16 kHz，每 100 毫秒一包，最多每秒一帧。低思考级别。静音保活也可能计费 |
| [千问 Qwen3.8 Omni Flash Realtime](https://help.aliyun.com/zh/model-studio/realtime) | 北京地域业务空间 ID 和对应 API Key。与通义千问国际站分开 | `qwen3.8-omni-flash-realtime`，16 kHz，手动提交。每秒最多一张 JPEG，[Base64 上限 256 KB](https://help.aliyun.com/zh/model-studio/client-events)。过大时降低质量，仍超限则停止。后续验证在图像前补充静音 |
| [豆包 Seed Realtime](https://docs.volcengine.com/docs/doubao-voice/seedrealtime?lang=zh) | 已开通服务的火山引擎语音 API Key | Doubao-Seed-Realtime-1.0，协议模型 `1.3.0.0`。16 kHz，每 20 毫秒一包，最多每秒两帧。会话期间用静音补齐间隔 |
| [MiniCPM-o 4.5 本机多模态会话](https://github.com/OpenBMB/MiniCPM-o-Demo/blob/main/docs-app/content/docs/en/realtime-api/chat.md) | 已运行的本机 Realtime Gateway 端口，无 API Key | `ws://127.0.0.1:端口/v1/realtime?mode=chat`，同一任务复用连接，按步骤提交 16 kHz float32 原声、图片和文字，关闭 TTS 和思考 |
| [MiniCPM-o 4.5 本机视频流](https://github.com/OpenBMB/MiniCPM-o-Demo/blob/main/docs-app/content/docs/en/realtime-api/video.md) | 同一本机网关，需支持 `mode=video` | 等待本机目标后初始化，每秒发送一包 float32 音频，可附 JPEG。视频输入无法逐步传入文字，每次决策重建会话，附上执行历史和前后画面。只在文本结束并回到 listen 时接受完整建议，可能比 chat 慢 |
| [OpenAI Realtime](streaming-0.7.md) | OpenAI API Key，与普通 OpenAI 共用 | 保留 `gpt-realtime-2.1` 的 24 kHz PCM、变化帧、逐步决策图和定向取消 |
| [OpenAI GPT-Live 1.2 · 实时音画](https://developers.openai.com/api/docs/guides/voice-webrtc?api=live) | 与 OpenAI 共用密钥，需要 Live 和 Responses 访问权限 | `gpt-live-1.2` 接收实时原声和屏幕视频，将任务委托给客户端。每步由 `gpt-5.4-mini` 查看决策图并生成动作，分别计费 |

## GPT-Live 1.2

在 macOS 14+ 的“模型与服务”中选择 **OpenAI GPT-Live 1.2 · 实时音画**，同意语音转写、全屏画面和麦克风原声后应用。可留空复用已保存的 OpenAI Key。Codex 登录无法代替 API Key。保存不启动会话，选择“应用并启动监听”或恢复监听后说出指令。请等当前任务结束再说下一句。若排队时只保留了文字，应用会提示重说，避免建立没有原声的计费会话。

- **传输和计费**。触发后，每个任务使用一个 [WebRTC 会话](https://developers.openai.com/api/docs/guides/voice-webrtc?api=live)。系统 WebKit 在独立进程内将 24 kHz PCM 和授权的屏幕图像编码为 Opus 和 H.264，画布大小为 1280 × 720。无需摄像头，不播放远端声音。密钥只用于本机服务向 OpenAI 发起 HTTPS 请求。初始化会预计 15 秒语音费用，会话启动后抵扣时长费用。任务结束时请求关闭连接，异常时最长保留 95 秒。网络中断可能无法确认最终用量。
- **桌面控制**。收到 [客户端委托](https://developers.openai.com/api/docs/guides/live-delegation) 和本机目标后，每步通过 Responses 将目标、操作记录、可用的实时转写片段和决策图发送给 [GPT-5.4 mini](https://developers.openai.com/api/docs/models/gpt-5.4-mini)。后续步骤包含上一张决策图。设置 `store=false` 和 `reasoning.effort=none`。委托或字幕本身不会触发键鼠输入。改口时保留同一轮音视频，丢弃旧决策和旧图。移到废纸篓仍需用户确认。
- **故障排查**。看到转写只代表本机听写成功。“建立会话”对应 Live API，“桌面决策”对应 Responses API。两者均使用 macOS 为 HTTPS 设置的手动 HTTP 代理和绕过列表，代理只负责建立 CONNECT 隧道。此适配器不处理代理认证、PAC 和仅 SOCKS 配置。WebRTC 音视频单独协商，HTTPS 可用不能保证媒体连接成功。已连接却没有收到委托时，请等本轮结束再说一次完整指令。不会自动重试、切换服务或用预设指令执行。

- **首步与完成条件**。首步不允许模型返回完成。纯问答单独标明“仅回答，未操作”。打开应用等请求需由模型提出具体动作，执行后再复核。普通监听在约 420 毫秒安静后结束收音，持续噪声下转写稳定 1.5 秒也会请求系统收尾。该时间不包含系统最终转写、模型决策和操作耗时。

### GPT-Live 验收

| 验收项 | 方式与结果 |
| --- | --- |
| 原生设置与共享 | **本机通过**。Apple 芯片 Mac 的 AppKit 窗口切换到 GPT-Live，要求重新同意三项共享，复用模拟密钥，保存后保持暂停。无原声的排队转写不会启动连接。未使用真实钥匙串 |
| 音视频与数据通道 | **本机通过**。早期应用包曾出现 ICE 协商超时和静态首帧未解码。改为音频、视频、数据通道共用一个 ICE 传输，等待协商完成，并补送最新静态帧。最终本地签名包连续 5 次通过。测试端将候选地址映射到本机接口，确认收到非零音频、成功解码视频、收到静默应答和关闭请求 |
| 模型及动作 | **模拟通过**。本机模拟 Live 委托和 Responses 建议，校验决策图顺序、改口、停止、错误会话、缺少委托、拒绝及迟到结果。没有执行桌面动作 |
| HTTPS 代理排查 | **无密钥网络对照**。在一台 Mac 上，旧版忽略了系统 HTTPS 代理。使用应用所用的 Python 直连在建立连接时超时，经系统代理请求 `GET /v1/models` 约 1.7 秒收到预期的 401。仅说明该路径可达。修复后另用模拟连接检查 CONNECT、TLS 目标、密钥隔离、超时及错误提示 |
| 修复前真实语音 | **失败**。用户在 Mac 试说后，两轮均从最终转写进入桌面决策，约 4.07 秒和 5.93 秒后直接记录 `model-finished`，没有动作提议或派发。用户确认未切到浏览器 |
| 修复后首步与语音 | **离线通过**。模拟首步误报完成、仅问答、停止、持续噪声和转写修订，另测打开应用时无关画面变化。**真实语音操作待复测**。需用户在已授权的 Mac 上启动监听，说“打开浏览器”，核对浏览器是否实际切到前台。Windows 和 Linux 尚未实现此通道 |

从仓库根目录运行。最后一项使用本机编译工具生成临时 WebRTC 对端，并使用本机网络接口。无需 API Key。

```sh
python3 -B -m unittest tests.test_gpt_live -v
desktop/local.sh run --offline --locked --features native-test -- --no-mic --no-screen
desktop/local.sh build --offline --locked --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/tests/live_peer.py build/desktop/Airstep.app/Contents/MacOS/Airstep
```

## 执行边界

桌面指令仍来自设备端转写。实时服务不接收摄像头画面。模型产生的语音不会播放，语音片段、字幕和不完整文本不会被当作桌面动作。Gemini Duplex 和豆包在说话时发送音画，完整转写到达后才提交目标。模型先调用 `get_observation`，Airstep 用工具结果传入目标、已执行步骤和请求编号。模型调用 `propose_step` 后，只有本机提交了下一次观察，才会收到下一步目标。模型没有按顺序调用工具时任务可能超时。

其他模式可在中间转写阶段请求一次受限导航。除 GPT-Live 外，采用单任务连接的服务在已发出决策后改口时丢弃原连接，避免旧回复串入新任务。请求编号、当前画面、焦点、可执行动作和上一步是否成功仍由原有流程检查。移到废纸篓必须手动确认。停止会取消待处理动作，无法撤回已经送到系统的输入。未实现自动换模型或断线重放。

## 听得到指令但没有动作

1. 设备端转写和模型决策是两个阶段。看到文字后，如果 Airbar 显示 `NO SCREEN`，请在“系统设置 → 隐私与安全性 → 录屏与系统录音”检查 Airstep 的录屏权限。缺少画面时不会把指令交给模型。系统允许后，等新画面就绪再重新说出指令。若系统提示重新打开，请退出重开，重新选择模型并确认共享。
2. 使用“仅聚焦应用”时，请将目标应用切到前台。执行键鼠操作还要求辅助功能、输入监控和系统事件发送权限。“引导模式”只显示提示。
3. `LIVE ERROR` 表示实时模型未能提供可用决策。在菜单栏查看错误。保存密钥不会验证模型，读取模型列表成功也不能保证 WebSocket 会话可用。检查模型访问范围、服务状态和网络。GPT-Live 需要 WebRTC，其他实时服务需要 WebSocket。不会自动改用其他模型或重放指令。
4. 本地临时签名的应用更新后，macOS 可能无法将旧授权匹配到新版本。若录屏开关已打开但应用仍提示缺少权限，先确认运行的是 `/Applications/Airstep.app`。退出应用，在系统录屏权限中移除旧的 Airstep 条目，手动添加并允许当前应用，再重新启动。无需清空其他应用的权限。参见 [Apple 对代码签名要求的说明](https://developer.apple.com/documentation/Technotes/tn3127-inside-code-signing-requirements)。

### macOS 输入授权

在 Airstep 的“系统权限”页点击对应的“前往授权”，由用户决定是否允许。若系统只打开隐私首页，进入 System Settings → Privacy & Security 下对应的项目。实测本机英文界面的名称如下。

| Airstep 中的名称 | 本机系统设置 | 用途 |
| --- | --- | --- |
| 辅助功能 | Device Control and Data Access（部分系统称 Accessibility） | 读取控件焦点、向目标输入框写入、核对地址栏。此权限范围很广，仅授予信任的应用 |
| 输入监控 | Input Monitoring | 发现用户键鼠接管，停止自动输入 |
| 屏幕录制 | Screen & System Audio Recording | 取得所选范围的画面，本应用不采集系统声音 |

若更新后开关已开启，但系统拒绝匹配旧签名，请仅选中对应列表中的 Airstep，点击减号移除旧条目。点击加号，按 Command + Shift + G 输入 `/Applications/Airstep.app`，添加并开启，按系统提示重启。不要选择项目构建目录中的同名副本。

## 2026-12-18 Gemini Live 复查

- **初次连接测试失败**。使用已保存的密钥读取模型列表返回 HTTP 200。通过原生桥接测试 `gemini-live-1` 的原始和最小配置，以及 `gemini-4-live` 的对照配置。三次均成功升级到 WebSocket，随后在 `setupComplete` 前收到 1011。这三次没有送出测试图像、音频或指令，没有执行动作。仅凭关闭码无法判定具体原因。
- **本地模拟通过**。模拟录屏未获授权，确认没有启动实时媒体或执行动作。通过本机 WebSocket 重现 1011，验证余额耗尽和普通 1011 分别显示，均不包含原始关闭文本。

### 1011 的代理对照

后续通过本机 HTTP CONNECT 代理建立 TLS 并完成 WebSocket 升级。使用完整配置和最小配置均在初始化阶段关闭。Google 的关闭原因明确指出预付额度已耗尽。直连未完成 TLS 握手，无法对比直连后的应用层响应。收到此类提示时，在 [AI Studio](https://aistudio.google.com/billing) 核对密钥所属项目的计费状态。其他 1011 仍单独显示，应用不会把所有 1011 都归为余额问题，也不会输出原始关闭文本。

### macOS 安装版真机验收

| 验收目标 | 操作、证据与结果 |
| --- | --- |
| 新版取得录屏权限 | **通过**。旧授权匹配签名失败。用户处理权限并重启后，macOS 对运行中的 Airstep 返回录屏、麦克风和语音识别均已允许。未验证无需重启的授权恢复 |
| 中文语音打开默认浏览器 | **首次失败，复测通过**。用户在 Gemini Live 下试说“助手，打开浏览器”，首次报告“未收到有效动作”。随后在保留系统代理的情况下，观察到 WebSocket 升级成功、默认浏览器进入前台，用户确认由语音打开。首次无动作的具体原因未确定，不能据此断言每次都能成功 |
| 后续验证及输入 | **未验证**。未取得模型确认新画面的证据。打开浏览器使用系统的应用启动接口，未覆盖鼠标点击、键盘输入、搜索、中断和删除确认。测试时未检测到辅助功能和输入监控授权 |

### 2026-12-18 连续语音与浏览器搜索

在没有敏感内容的窗口连贯说“打开浏览器，帮我搜索太空新闻”。也可以分两句说“打开浏览器”和“帮我搜索太空新闻”。只有选用唤醒词模式时才需要每句以“助手”或“Airstep”开头。移动鼠标本身不触发接管，点击、拖拽、按键或滚动仍会接管。不要在确认结果前切换窗口。如需中断，可说“停止”或右击菜单栏图标。

Gemini Live 现在区分未收到工具调用、请求编号不符、重复动作、服务端中断、连接中止和媒体未就绪。若完整的一轮没有工具调用，或模型重复已执行且不允许重复的动作，最多在原连接内用新请求编号再判断一次。会再次发送同一决策图和文字，不重放原声，不延长原有决策超时。中断、撤销、无效参数和过期编号直接停止。仍由模型选择每一步。没有按语音内容匹配搜索流程或预设搜索网址。

| 环节 | 标准与证据 |
| --- | --- |
| 真实 Gemini、合成输入，未操作桌面 | 首轮等待初始化超时，之后三轮在第二步重复要求打开浏览器，被本机拦截。第 5 轮用静音、固定中文目标及五张合成图，模型依次给出打开、聚焦地址栏、输入、提交、完成。重复打开和重复提交各拦截一次。该轮通过，单次样本不足以确认稳定性 |
| 本地模拟 | 30 轮 AppKit、Rust、Python 联调通过，每轮五次观察和四次模拟操作。另测旧编号、无动作、重复提交、清屏后等待新画面和停止取消排队指令。无真实麦克风、浏览器输入或联网搜索 |
| 连续指令 | 当前任务成功结束后，最多接续一条符合所选触发方式的最终转写，排队最多 10 秒。接续时等待新画面，不复用已清除的旧画面。焦点应用或显示器变化、暂停、超时和接管会取消等待 |

### 免唤醒版复测

- **Mac 真机搜索未通过**。前一版用户确认浏览器已打开，但没有输入关键词。系统拒绝了辅助功能授权匹配，执行器无法通过键鼠检查。该次未取得具体模型动作，无法确定是否还有其他原因。
- **免唤醒模式的技术测试通过**。模拟外部服务下无需前缀的首条指令和跟进指令、可选唤醒词拦截、紧急停止和删除确认。Gemini Live 在一次提前请求被转写修订撤销后，等最终转写再请求决策，避免每次中间修订都重连。Windows 和 Linux 仅测试了共享代码中的合成转写分支。
- **稳定性标准**。从非浏览器窗口开始，连续三次免唤醒试说，每次只打开目标浏览器一次、只提交一次正确关键词并显示相应搜索结果，用户确认且模型给出最终验证。另测分句跟进及用户接管。当前缺少通过这些验收的真机证据。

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
