# Airstep

简体中文 | [English](README.en.md)

Airstep 是一个面向 Windows、macOS 和 Linux 的桌面助手原型。Python 进程在本机提供控制面板。用文字或语音提问，听取答复，查看拟执行的动作。默认只预演。0.2.0 包含可选的原生托盘和三个本地安装候选包，尚未逐平台安装验证。

## Rust 桌面端（0.3.0-dev，实验中）

默认只显示一个菜单栏或托盘图标，点击展开原生小面板。可输入文字、查看预演、确认单步操作或停止。收起会取消当前任务。点“语音与屏幕…”打开浏览器完整面板。Rust 管理桌面进程和操作状态，仍需 Python 3.9+ 运行本地服务。原有 0.2.0 安装包不含此版本。

在已有 Rust 和对应平台工具链的环境下，从项目根目录运行以下命令。追加 `-- --show` 可在启动时展开面板。

```sh
cargo run --manifest-path desktop/Cargo.toml --locked --offline
```

仅在 macOS ARM64 上构建并体验过部分流程。Windows 和 Linux 适配代码尚未在目标系统编译或运行。详见[迁移方案、运行条件与验证记录](docs/rust-desktop.md)。

## 从项目目录启动

只需已有的 Python 3.9+ 和桌面浏览器，推荐 Python 3.12。预演不需要安装依赖、系统授权或 API 密钥。

```sh
python -m airstep demo
python -m airstep doctor
python -m airstep --open
```

macOS 和 Linux 可用 `python3`，Windows 可用 `py -3`。当前开发机可直接运行 `.venv/bin/python -m airstep --open`。去掉 `--open` 可以自行打开终端给出的临时链接。链接含本次进程的随机令牌，请勿转发。按 Ctrl+C 关闭服务。

1. 先输入“现在几点了”，试试“向下滚动；press tab”。面板会显示计划并朗读中文说明。可在右侧关闭朗读。
2. 如需语音输入，先阅读右侧数据去向。点击麦克风，确认后说一句话。浏览器只在收到最终转写后提交。再次开麦会打断朗读。使用本机转写时，点第二次结束录音，最长 20 秒。
3. 如需视觉输入，点击“选择共享窗口”。选择不含隐私的测试窗口。提问时获取一帧，最长边 1280 像素。未连接模型时只能报告画面尺寸和变化。点击“停止共享”结束捕获。
4. 页面内点“停止”或按 Esc，取消本轮、停止录音和朗读并关闭共享。页面聚焦时一秒内连按两次 Esc 锁定面板，点“清空对话”恢复。停止不撤回已发送的数据或输入事件。

**授权边界**　语音输入需要麦克风，屏幕共享需要浏览器及系统允许。可选真实模式可能需要辅助功能和输入监控。可先拒绝权限，继续使用文本预演。项目不会自动安装软件、修改权限或配置模型凭据。

## 本地指令

| 用法 | 范围 |
|---|---|
| 你好、现在几点了、停止 | 无模型也能回应或中断 |
| 向下滚动、向上滚动、`scroll -3` | 正数向上，负数向下，幅度 1 到 5，实际距离随平台变化 |
| 下一页、上一页、`press tab` | 允许 tab、up、down、left、right、page_up、page_down |
| 点击、`click` | 单击当前指针所在位置 |
| `click 120 60` | 仅预演，坐标相对于缩放后图像左上角，须有画面 |
| `type Hello`、`输入 你好` | 仅预演单行文本，语音说明只读字符数 |
| `scroll -2; press tab` | 分号分隔，最多六步，只预演，任意一步无效则拒绝整组 |

## 可选的自由对话、视觉规划和语音转写

默认使用规则和简短回答。**自由多轮问答需要已运行的本机模型服务**。下面的端口与模型名仅作示例，按现有服务替换，不会下载或启动模型。两类服务可任选一种或组合使用。

```sh
python -m airstep --open --model-port 8080 --model my-vision-model
python -m airstep --open --stt-port 8081 --stt-model whisper-1
```

- 对话使用 `http://127.0.0.1:<端口>/v1/chat/completions`。开放问题带最近四轮模型对话，开启共享时附当前 JPEG。服务需要返回兼容的 `choices[0].message.content`，内容为 JSON 字符串，如 `{"reply":"建议向下滚动。","steps":["scroll -3"]}`。有画面时需要支持图片的模型。默认仅预演模型建议。
- 语音转写使用 `/v1/audio/transcriptions`，multipart 字段为 `model` 和 `file`。服务应支持当前浏览器录制的 WebM、MP4 或 Ogg，返回 `{"text":"向下滚动"}`。未指定端口时使用浏览器识别，支持情况因浏览器而异。
- 本机 HTTP 适配器不带凭据，不跟随重定向。只连接你信任的本机服务。服务自身可能保存或转发数据。
- **浏览器语音可能联网**。[SpeechRecognition](https://developer.mozilla.org/en-US/docs/Web/API/SpeechRecognition) 可能向厂商发送声音。[SpeechSynthesis](https://developer.mozilla.org/en-US/docs/Web/API/SpeechSynthesis) 优先选匹配的本机声音，没有时使用浏览器默认实现。需要严格离线时关闭朗读，并用文字或确认离线的本机转写服务。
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

模型须能在同一次请求里看两张图片，并按 [验证协议](airstep/providers.py) 返回 `{"pass":true,"evidence":"可见结果"}`。不需要配置凭据。请对照实际服务替换示例名称与端口。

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

Python 测试仅用标准库。JS 检查需要已有 Node 22+，浏览器集成测试还需要 Chrome。可通过环境变量 `CHROME`、`PYTHON` 指定可执行文件。第二次浏览器测试还模拟规划、验证和键鼠驱动（示例为 POSIX shell 语法）。浏览器测试使用临时目录和模拟媒体，不读取真实屏幕或麦克风。`CHECK_LOCAL_VOICE=1` 可额外静音探测已有的本机中文合成声音。查看单独输出的状态，模拟测试通过不代表合成探测成功。

详见[架构和 Freefall 调研](docs/design.md)及[各平台验证记录与后续计划](docs/validation.md)。
