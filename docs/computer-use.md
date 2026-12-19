# Airstep 0.5.3 原生 Computer Use

> 本文记录 0.5.3。当前版本的设置、语音、模型连接和验收请看 [0.6.0 原生设置与实时音画](native-streaming.md)。

2026-12-16 在 macOS ARM64 本地构建。实验版本。应用目录里的 0.5.2 没有被替换。原生版本的技术测试、合成界面上的模型测试和真实桌面验收分开记录。

## 使用

1. 在 Mac 菜单栏 A 退出旧进程，再打开项目内的 `build/desktop/Airstep.app`。也可自行使用 `dist/desktop/Airstep-0.5.3-Darwin-arm64.pkg` 或同名 ZIP。程序只有本地临时签名，安装器未签名，未公证。若系统拦截请勿绕过。
2. 需要 Python 3.9+、macOS 14+、设备端听写语言和支持图像的模型。麦克风、语音识别和录屏由用户自行授权。操作控件、输入、滚动等还需要辅助功能和输入监控。启动时暂停，手动恢复监听后共享指针所在显示器全屏。鼠标活动本身不中断任务，键盘输入可接管。图标可点击穿透，可跟随鼠标及定位目标，右键顶部菜单栏 A 停止，左键菜单选择退出。
3. 菜单栏 A → 模型与服务 → Codex CLI。已有登录时可留空模型名。阅读说明，允许文字和所选范围的截图外发后保存，再从菜单恢复监听。也可以选择已有的本机兼容视觉服务，填端口和模型名。应用成功的配置在重启后保留。Claude Code 和其他仅文字服务无法操作原生桌面。
4. 启动监听后可直接发出指令。Mac 可选唤醒词或按住说话。可试“打开浏览器，给我搜索太空新闻”“打开 example.com”“在当前输入框输入你好”。本机 HTTP 模式会将完整转写和画面自动交给指定服务，不要求唤醒词，该服务也可能联网。避免显示或口述隐私。语音识别可能误听，唤醒词和敏感词过滤无法排除全部误触发。使用模型可能计费。
5. 普通受支持操作无需确认。说“停止”、右键菜单栏 A 或按 Control + Option + 句点立即中断，连续两次按快捷键锁定。Control + Option + 空格暂停或恢复，快捷键须注册成功。停止可以阻止后续步骤，无法撤回已提交的系统操作或已发送的请求。
6. 删除只接受前台访达可核对的单个普通文件。需在 15 秒内按 Control + Option + 回车或点菜单确认。语音不能确认。再次核对窗口、选中项、路径、设备、inode 和修改时间，然后调用系统废纸篓。拒绝目录、符号链接、隐藏路径、个人目录外文件、Library、长路径、批量或永久删除。无法取得文件 URL 时会拒绝。

在项目根目录可以用下面的方式启动。第一行禁用传感器。第二行仅适用于你已同意使用 Codex 账号并发送指令和整屏画面的情形，两种启动方式选一种。计时开关只输出耗时和图片数量，不输出任务和图片内容。

```sh
build/desktop/Airstep.app/Contents/MacOS/Airstep --no-mic --no-screen
AIRSTEP_TIMINGS=1 build/desktop/Airstep.app/Contents/MacOS/Airstep --provider codex --allow-images
```

## 决策和执行

- [Rust 状态机](../desktop/src/state.rs)只负责状态、请求编号、停止和超时。原生任务经过[私有管道](../airstep/desktop_pipe.py)进入[视觉决策](../airstep/computer.py)。无模型、无图、服务改变、非法输出、过期或停止都不能切换到命令匹配。独立网页端另有预演规则和确认流程。
- Mac 使用设备端语音最终转写。系统返回最终结果前只允许本地停止。静音检测不依赖指令词。ScreenCaptureKit 按最多 30 帧/秒采集，忙时丢弃积压帧，按需异步编码 JPEG，私有管道在独立线程写入。模型每轮至多接收前后两张图和简短操作历史。只接受一个完整的结构化动作。后续轮次还需明确验证上一步，最多六步、总时限 90 秒。新画面不代表成功。模型核验仍可能出错。
- [Mac 执行器](../desktop/src/computer.h)只接受受限工具。模型选择打开常用目录、浏览器、明确口述的 HTTPS 域名及简单路径，或滚动和导航键。Mac 还可定位文字、点击唯一可见的同名导航按钮、聚焦浏览器地址栏和输入用户原话。没有固定搜索引擎、搜索 URL 模板或按短语预排的动作序列。提交只允许刚才输入的查询与前台浏览器同一地址栏内容完全吻合的情况。浏览器原生地址栏支持文本框和组合框，无需固定工具栏层级或预先全选。优先整体替换地址栏值，需要时主动选择旧内容。网页表单不走这条替换路径。自动补全导致内容不一致时禁止提交。模型可用坐标定位文本控件，不能任意点击坐标、按键或运行终端命令。详见[通用输入引擎与验收](input-engine.md)。
- [Codex 适配器](../airstep/connections.py)通过现有登录按步调用临时只读进程，关闭搜索、Shell 和插件等工具。图片通过私有临时目录交给 CLI，正常退出或取消时清理，异常断电可能残留。使用 `model_reasoning_effort="none"`，只影响子进程，不改全局配置。模型支持范围见 [OpenAI 推理设置](https://developers.openai.com/api/docs/guides/deployment-checklist)。遇到不支持的档位或连接错误时不尝试预设动作。
- Windows 使用 System.Speech 和主屏截图，Linux 使用 GTK 3、X11 根窗口、arecord 和已有本机转写服务（启动时指定 `--stt-port` 及可选 `--stt-model`，录音段长 6 秒）。均需现有 pynput 和相应后端，使用[独立适配器](../airstep/portable.py)。除打开、受限网址、滚动与导航键外，还支持由模型选择可核对的文本控件并输入原话。未绑定控件的动作在派发前重新检查画面，变化时可请模型重新判断。窗口内 Esc 停止，Windows Ctrl+R、Linux F9 恢复。未实现 Mac 的跟随图标、地址栏搜索、删除及连续视频采集。Wayland 不支持真实输入。

## 延迟研究

| 公开资料 | 可以据此判断的内容 |
|---|---|
| [OpenAI 的 Skydive 说明](https://openai.com/index/meet-skydive/) | 连续桌面视频和直接音频令模型在操作中也能观察环境。17 倍和 26 倍比较的是同模型看到新信息后点击的响应速度。OSWorld 2.1 完整任务约从 11 分钟降为 2 分钟。官方没有公开可照搬的完整模型、推理栈和逐步绝对时延。 |
| [PastAGI 时延分析](https://pastagi.com/engineering/openai-skydive-latency-teardown/) | 采集上传、视觉上下文处理、生成、派发和应用响应需要分段统计。文章的估算区间不能当成实测。 |
| [Freefall](https://github.com/walidboulanouar/freefall) 和 [BENCHMARKS](https://github.com/walidboulanouar/freefall/blob/main/BENCHMARKS.md) | 常规路径逐行派发，Live 预览模式保持多模态连接，按画面变化送帧。内置命令可跳过模型，Airstep 没有沿用该路径。其 step 9 静态屏幕模拟基准中搜索首动作中位数 2058 毫秒、完成 3052 毫秒，模型首令牌时间由测试脚本设定。 |
| [Open Skydive](https://github.com/rikinshah787/open-skydive) | 项目自报 42 毫秒来自本地彩色目标反应测试，每次点击没有模型往返，无法代表一般任务的视觉推理速度。 |
| [OSWorld-Human](https://arxiv.org/abs/2506.16042) | 规划和反思请求占据主要耗时，长轨迹后段会变慢。因此合并复核和下一步选择，限制历史和图片数量。 |
| [One Step, Four Clocks](https://arxiv.org/abs/2611.31522) | 区分环境变化、可观察、决策提交和动作到达。Chronotope 在作者的 27B 实验中相对 Agent S3 将端到端延迟中位数降低 85.5%。该结果限定于其任务和实验环境。 |
| [Agent S4 论文](https://arxiv.org/abs/2610.28601)及[开源仓库](https://github.com/simular-ai/Agent-S) | 采用演化接口和 Qwen3.8-27B，在 OSWorld V2 上报告 21.3% 严格二元成功率。不能与旧版 OSWorld、其他模型或不同评测条件下的分数直接比较。 |

真正影响当前速度的是模型请求。现有 HTTP 适配器可复用空闲连接。Codex CLI 每步启动进程，等待完整输出，尚未实现常驻多模态会话、模型端音视频流或跨步视觉缓存。下一步应在保留相同工具边界的情况下对比常驻传输与每步启动的耗时，同时统计正确率、图像过期率和中断延迟。

## 验收记录

| 项目及标准 | 测试和证据 | 状态 |
|---|---|---|
| 同一目标在不同界面下应由模型作不同决定 | 真实 Codex CLI 0.164.0，合成备忘录画面返回打开浏览器（10.05 秒）。同一句话配已聚焦地址栏则返回输入，再根据后图提交，最后读到结果页。见[合成窗口](../desktop/tests/scene.m)和[测试程序](../desktop/tests/codex_scene.py) | 模型实测通过，桌面和执行模拟 |
| 降低推理开销 | 同一句“打开浏览器，给我搜索太空新闻”，从合成地址栏起测，low 三次往返 9.297、18.155、11.802 秒，合计 39.254 秒。none 两次尝试在 60 秒超时，日志出现断连。重测依次 9.412、8.905、9.508 秒，合计 27.825 秒 | 重测通过，曾超时。每档仅一轮完整样本，无法归因或承诺加速倍数 |
| 无模型不执行，模型不能自行越权 | [Rust 测试](../desktop/src/state.rs)、[Python 决策测试](../tests/test_computer.py)及[管道测试](../tests/test_desktop_pipe.py)检查拒绝、过期、服务切换、停止和迟到回复 | 技术测试通过 |
| 真实 Mac 应用启动，图标随目标移动且不挡住鼠标 | [窗口检查](../desktop/tests/windows.m)以传感器关闭模式实启，窗口 42×42，图标中心距系统光标 42.6 点。[AppKit 测试](../desktop/tests/native.inc)验证目标移动、负坐标屏幕及穿透 | 本机窗口通过，控件及多屏模拟，未真人拖动体验 |
| 输入、聚焦、提交都要单步验证 | [离线测试](../desktop/tests/computer.py)驱动真实 AppKit、Rust、JPEG、HTTP 和私有管道。20 轮，每轮四个模拟动作、五次脚本模型响应。较弱画面变化曾超时，增加小变化检测后用原始低对比度帧重测通过。最终运行到模拟首动作 P50/P95 9.13/30.59 毫秒，四步到核验 461.05/772.08 毫秒 | 模拟通过，排除了真实推理、语音和浏览器耗时 |
| 删除确认、停止与接管 | 注入确认、停止、过期、文件替换与重复确认事件。仅同一目标一次成功。未触碰真实文件 | 模拟通过，系统辅助功能、真实输入接管和废纸篓操作未验证 |
| 真人语音到真实任务完成 | 需要用户授权麦克风、语音和录屏，输入另需辅助功能和输入监控。须用非敏感测试桌面并允许模型接收对应画面 | 未验证，未上传真实桌面 |
| 网页回归及驱动兼容 | Python 两环境各 78 项，Rust 6 项。Chrome 模拟媒体检查共享、停止、偏好设置和视觉验证，Mac Vision 识别合成画面 | 技术及模拟测试通过 |
| Mac ARM64 ZIP、PKG | 分别解包比较、校验 SHA-256、检查应用临时签名 | 包检查通过，安装升级、卸载、发布签名和公证未验证 |
| Windows ZIP、Setup.exe，Linux tar.gz、DEB | Mac 上对 Rust 适配器做宿主类型检查，Python 模拟系统和测试打包结构 | 四个包均未在对应平台生成、安装或验收。各平台需原生工具链和桌面，Setup 另需 Go，DEB 另需 dpkg-deb |

## 本地复测

在项目根目录使用已有工具链。下列离线测试不会调用真实模型。模拟模型只在测试代码中，普通构建不会启动它。

```sh
python3 -B -m unittest discover
.venv/bin/python -B -m unittest discover
desktop/local.sh test --locked --offline
desktop/local.sh run --locked --offline --features native-test -- --no-mic --no-screen
python3 desktop/tests/computer.py
desktop/local.sh build --locked --offline --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/distribute.py build/rust/target/release/airstep-desktop
clang -fobjc-arc -framework AppKit -framework CoreGraphics desktop/tests/windows.m -o build/check-windows
build/check-windows "$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep"
(cd dist/desktop && shasum -a 256 -c Airstep-0.5.3-Darwin-arm64.sha256)
AIRSTEP_SIMULATION=1 PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_VISION="$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep" PYTHON=.venv/bin/python node tests/browser.mjs
```

以下可选测试使用已有 Codex 登录并可能计费，只发送程序绘制的虚构窗口和固定测试指令。流程依据模型输出更新虚构窗口，不向真实应用发送按键。

```sh
AIRSTEP_TIMINGS=1 python3 -B desktop/tests/codex_scene.py --use-existing-codex
```
