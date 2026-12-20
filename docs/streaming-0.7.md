# Airstep 0.7.0 原生密钥、实时调度和验收

2026-12-16，macOS ARM64 本地实验构建。与[上一版记录](native-streaming.md)分开计量。没有上传真实画面、调用付费服务、写入系统密钥库或更改授权。

新增音画服务和验收范围见[实时模型](live-models.md)。后续的本地耗时对照见[桌面操作耗时复测](latency-0.7.md)。

## 从应用中使用

1. 在 Mac 上退出旧实例，打开本地构建的 `build/desktop/Airstep.app`，从菜单栏 A 进入“模型与服务”。Windows 展开托盘面板后按 Ctrl+M，Linux 从托盘打开相同选项。也可用 `--settings` 直接启动设置。设置期间暂停监听。
2. 选择支持图像的云服务，填写模型名和 API Key。Mac 的 OpenAI Realtime 已固定模型。确认允许传输的数据，保存，再从菜单恢复监听。Windows 用 Ctrl+R，Linux 可用 F9。保存只检查配置格式和本地存取，无法证明远端密钥有效或账户有额度。
3. 下次启动恢复上次应用的服务及共享选择，手动开启监听。密钥框留空复用，填入新值可替换。原生窗口不会显示旧值。OpenAI 与 Mac Realtime 共用一条，Anthropic、Gemini、通义千问国际和 OpenRouter 各自独立。自定义兼容服务仍要求启动环境提供可信 HTTPS `AIRSTEP_API_BASE`，按主机、端口和路径区分条目。本机服务和 Codex CLI 无需填写。删除密钥请使用系统密钥管理工具。
4. Mac 连接外部模型后，默认直接说出任务，也可在设置里启用唤醒词。Realtime 要另行同意发送原声。触发后可发送最多 0.6 秒前置音频、后续语音、转写和当前显示器全屏图片。勾选“只发送决策图”可停用后台图片，仍发送原声和每步决策图。该选项随配置保留。启用背景画面可能增加费用，避免在敏感画面上使用。
5. 说“停止”、右击菜单栏 A 或按 Control + Option + 句点停止。鼠标移动、点击、拖动和滚轮本身不取消命令。手动键盘输入可接管。若终稿已收到、完成 1 至 5 步且没有待派发动作或删除确认，可以在 20 秒内选“重新看屏并继续上次任务”。须有同一显示器的新画面，模型复核历史，不能直接重放已执行步骤或立即提交。主动停止、锁定、暂停和更换设置会清除恢复信息。

[原生密钥流程](../desktop/src/vault.rs)先验证服务、模型、授权和设置版本，再由后台线程访问系统接口。接受 1 到 2048 个可见 ASCII 字符。系统项不存在时，可以沿用已有环境变量。密钥库拒绝访问或缺失时提示错误，无明文文件回退。新输入仅经应用进程内存及私有标准输入管道交给服务，应用不将它放入命令行、环境变量、日志或普通配置文件。服务使用期间进程内存会含密钥。

| 系统 | 存储位置与条件 | 这次检查的范围 |
| --- | --- | --- |
| macOS | [钥匙串](https://developer.apple.com/documentation/security/keychain-services)，服务名 `local.airstep.rust.desktop.api`，条目按服务商区分 | [Security 接口](../desktop/src/keychain.m)编译和链接通过。AppKit 窗口真实运行，存取由内存替身完成。真实钥匙串跨重启、拒绝访问和签名变化未验证 |
| Windows | [凭据管理器](https://learn.microsoft.com/en-us/windows/win32/api/wincred/ns-wincred-credentialw)，当前用户的 `Airstep/api/<服务>` 通用凭据 | [Win32 适配器](../desktop/src/windows.rs)仅在 Mac 上做 Rust 类型检查。需 Windows 实机验证编译、掩码输入、存取和重启 |
| Linux | 已有 [libsecret](https://gnome.pages.gitlab.gnome.org/libsecret/func.password_store_sync.html) 和可用的 Secret Service，默认集合，按 provider 保存 | [GTK 适配器](../desktop/src/linux.rs)仅在 Mac 上做 Rust 类型检查。需 Linux 桌面会话验证编译、解锁、存取、重启和缺库错误 |

## 当前项目的重启与鼠标行为

正常启动时，桌面端从[本机配置](../desktop/src/profile.rs)恢复最后一次应用成功的选择。macOS 使用 `~/Library/Application Support/Airstep/desktop.conf`，Windows 使用 `%LOCALAPPDATA%/Airstep/desktop.conf`，Linux 使用 `$XDG_CONFIG_HOME/airstep/desktop.conf`，未设置时使用 `~/.config/airstep/desktop.conf`。显式传入服务或端口等启动参数时不覆盖该文件。旧版本没有写入的配置需先应用一次。设置和监听分开，重启不自动启动麦克风或录屏。共享只对已选择的服务生效。切断连接清除所选服务和共享开关，保留系统密钥。

| 验收内容 | 方法与本次结果 |
| --- | --- |
| 恢复设置、共享开关、手动监听 | macOS 上程序驱动真实 AppKit 测试窗口，选择 Gemini Live，点开转写、视觉画面和麦克风原声，启用只发送决策图。退出再启动后四个开关均开启、密钥框空白、传感器关闭。切断连接后服务及共享已清除。使用隔离文件和模拟密钥库，未读取真实密钥。 |
| 错误处理 | Rust 测试验证手动恢复时复用模拟密钥、配置文件不含该密钥、无效端口不覆盖已保存配置、损坏的记录或作用域变化阻止恢复，以及停止后迟到的回复无法开启监听。 |
| 跟随鼠标 | 检查深浅主题下暂停、监听、听到声音、待确认四个原生视图。移动事件只更新小表情。Mac 任务保持开始时的显示器，滚动前检查原位置所属窗口。目标、焦点、画面变化仍可能中止操作。 |
| 移动、点击和滚动 | 30 轮模拟浏览器与搜索任务中持续注入移动事件，均完成模拟复核。新版在这些任务中也注入模拟点击、拖动和滚轮，任务继续。第三轮改用键盘输入测试接管。Windows、Linux 的原生语音输入路径仅测试了模拟监听器。独立网页 F8 流程保留原有中断规则。 |
| 尚待实测 | 真实钥匙串跨重启、已授权设备的手动监听、物理鼠标与多屏滚动、真实模型连续操作以及 Windows、Linux 桌面运行。 |

在项目根目录用隔离文件复测两次启动，测试构建禁用真实凭据和采集。

```sh
desktop/local.sh build --locked --offline --features native-test
(
  export AIRSTEP_TEST_PROFILE_DIR="$(mktemp -d "$PWD/build/rust/tmp/relaunch.XXXXXXXX")"
  export AIRSTEP_VIEW_CHECK="$AIRSTEP_TEST_PROFILE_DIR"
  build/rust/target/debug/airstep-desktop --no-mic --no-screen &&
  AIRSTEP_TEST_REOPEN=1 build/rust/target/debug/airstep-desktop --no-mic --no-screen
)
```

## 实时任务如何调度

- [采集与编码](../desktop/src/stream.h)允许空基准下的首帧。编码结果仍属于当前会话、来源未变、授权条件仍满足时才更新基准。按编码和发送成本调整间隔，后台约 0.5 至 1.5 秒一次，仅限变化帧。决策另外附带当前目标图。
- [Rust 发送队列](../desktop/src/outbox.rs)和 [Realtime 调度器](../airstep/realtime.py)各自只保留一张待发后台图，队列等待超过 450 毫秒淘汰。按原始帧号去重，决策图覆盖等待中的旧图。音频和控制有序，取消优先。首次握手过慢可能丢弃过期背景图。控制与图片逻辑分队列，仍共用一条 Foundation WebSocket，已写入的消息不能撤回。输入是 PCM 和离散 JPEG，未接入 H.264 视频或独立 WebRTC 链路。
- [语音修订](../desktop/src/panel.m)立即撤回未派发建议，连续中间转写合并 140 毫秒，终稿立即重新观察。已派发的提前导航只接受前缀不变的追加指令，动作后必须取新图。任务完成前可暂存一条新唤醒的终稿，只有原任务通过核验且新指令未超过 5 秒才继续。不会自动批准删除。
- [Realtime 取消](https://developers.openai.com/api/docs/guides/realtime-conversations/)用请求标记绑定 response.created 的 ID，定向发送 response.cancel，等待同一回复的完成或取消，最多等 3 秒。迟到的旧回复作废。断线、未知归属或超时停止。流式增量只用于计时，仍显式请求逐步决策，仅完整且通过校验的 JSON 能执行。
- [Codex](../airstep/codex_session.py)保留进程预热和按任务隔离，改口时中断活动 turn。普通 HTTP 请求可能继续在途并计费，旧结果没有执行资格。没有新增按语音关键词选择动作的路径。
- [执行校验](../desktop/src/computer.h)绑定任务、修订、决策序号、画面时刻和显示器，按可用性检查 PID、窗口、焦点及输入接管。画面变化后仍需模型复核。[局部区域和焦点差异](../desktop/src/feedback.h)只做诊断，尚无足够真实样本允许提前结束等待。Mac 访达移到废纸篓仍要在 15 秒内手动确认。Windows 和 Linux 保持分段语音与逐步截图，没有移植 Mac 实时音画和接管恢复。

## 离线验收

| 标准 | 操作和证据 | 结论 |
| --- | --- | --- |
| Mac 启动仅小图标，设置独立打开 | [打包窗口检查](../desktop/tests/windows.m)禁用传感器启动，测得 42 × 42 标识和 552 × 612 设置窗。复查应用自身渲染的设置画面。运行中偶见系统输入法 IMK 端口告警，复测窗口仍正常 | 本机窗口检查通过。未实测输入法交互 |
| 保存、更新、空白复用、隔离和拒绝 | [AppKit 测试](../desktop/tests/native.inc)切换服务、点击保存、重开、留空复用，检查密钥留空、同一服务的共享开关回显，拒绝未同意原声的 Realtime。Rust 测替换和访问失败，[Python 测试](../tests/test_native_keys.py)核对请求头、端点、回显和私有管道 | 真实控件程序驱动通过，模拟密钥库和模拟网络通过。三端真实凭据均未验证 |
| 首帧、去重、重开、过期与节流 | 提供的复现脚本在旧版累计发送 0 张，修复后序列为 `1 1 2 2 3 4 4 5 5`。[仓内复测](../desktop/tests/check_frames.py)另测只发决策图和随机出现的矩形按钮，30 次每次仅多发一张 | 合成画面通过。未测真实按钮出现至正确点击的耗时 |
| 改口优先，接管后不重复，搜索逐步核验 | [Mac 回环场景](../desktop/tests/computer.py)共 30 轮。第一轮半句导航，第二轮将旧请求保留 800 毫秒，新请求在旧请求开始后 53.12 毫秒抵达，第三轮显式接管恢复。其余直接给出终稿。共 150 次有效决策和 1 次被替代请求 | 模拟 30/30 通过，无超时。首动作 P50/P95 为 4.69/157.71 毫秒，四步加核验为 447.09/589.72 毫秒。时间从注入合成转写开始，含约 45 毫秒模拟改口等待的只有第二轮 |
| 连接复用、取消和断线保护 | [Foundation 本机回环](../desktop/tests/socket_stream.py)连续三轮，每轮一条连接、PCM、三份图像、两次回复。[协议测试](../tests/test_stream.py)覆盖错误 ID、迟到完成、取消超时、断开、不完整回复、Codex 中断和复用 | 本机传输、模拟服务通过。未连接云端 |
| 原生和网页回归 | Rust 10 项，系统 Python 和项目虚拟环境各 94 项。网页模拟和 Vision 读取合成画面通过 | 本机技术检查通过 |
| macOS ARM64 ZIP、PKG | 构建、SHA-256 和载荷检查，ZIP 解压后与本地应用比对，临时签名校验 | 构建通过，未安装、未公证、无正式发布签名 |
| Windows、Linux 安装运行 | 本机无对应操作系统，宿主类型检查无法覆盖目标链接和运行 | 未构建或验收这两端安装包，需对应系统和原生工具链 |

### 调度开销

[脚本对照](../desktop/tests/scheduler.py)每格 30 次，表中为 P50 / P95 毫秒。冷启动含启动 Python 协议模拟进程，预热组从模拟握手或初始化结束开始。三种 Realtime 场景的工作量不同。这些值仅用于复现调度开销，不能推算真实模型速度、正确率或费用。

| 本地模拟场景 | 冷启动 | 预热后 |
| --- | --- | --- |
| Realtime 只发决策图 | 40.25 / 43.17 | 0.47 / 0.52 |
| Realtime 加一张变化图 | 40.14 / 40.77 | 0.72 / 0.90 |
| Realtime 加变化图、30 帧合并、定向取消和新决定 | 42.70 / 43.74 | 1.21 / 1.30 |
| Codex 单次图文请求 | 42.41 / 43.46 | 0.36 / 0.39 |

真实语音、桌面输入、窗口切换、弹窗、滚动、动画、连续追问和接管仍需用户授权的无敏感内容测试桌面。真实 Realtime 需有效账户、密钥及外发和计费许可。真实 Codex 需允许使用已登录账户。上次 Codex 超时仍待复测。需在相同模型下分别测冷启动和热会话、正确点击时间、任务成功率、上传量及超时率，再用更多样本确认长尾。

## 本地复测

以下命令在项目根目录运行，使用已有工具链和模拟数据。无需填写 API Key。

```sh
desktop/local.sh test --locked --offline
python3 -B -m unittest discover
desktop/local.sh run --locked --offline --features native-test -- --no-mic --no-screen
python3 -B desktop/tests/check_frames.py
python3 -B desktop/tests/socket_stream.py
python3 -B desktop/tests/scheduler.py
AIRSTEP_TIMINGS=1 python3 -B desktop/tests/computer.py
desktop/local.sh build --locked --offline --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/distribute.py build/rust/target/release/airstep-desktop
build/desktop/Airstep.app/Contents/MacOS/Airstep --settings --no-mic --no-screen
```

默认关闭诊断。设置 `AIRSTEP_TIMINGS=1` 后，标准错误输出固定指标名、耗时、计数和结果分类。可检查语音起点估计、首动作、终稿到派发、取图到首个增量、首个增量到完成、队列和编码、派发时帧龄、执行、停止和模型往返。Codex 另分锁等待、启动、初始化、线程准备和 turn/start。只在服务提供相应增量时统计首个文本片段。声音阈值可能受环境声影响。传输字节按写入助手管道的 JSON 计量，无法代表实际账单。反馈中的 -1 表示没有对应控件或焦点信号。
