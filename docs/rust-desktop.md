# Rust 桌面端迁移方案

> 历史记录。现行版本的图标、原生语音、控制权限、构建与验收见 [0.5.3 记录](computer-use.md)。以下命令和测试结论对应当时的开发版本。

## 现状与目标

基线为 0.2.0。原入口是 Python，三个托盘进程分别使用 Swift、PowerShell、GTK，菜单打开浏览器。规划、模型、视觉验证、F8 与输入接管由同一个 Session 和设备层实现。录音、朗读、共享和前后帧采集依赖浏览器。迁移期间保留原入口和旧版打包路径，已有 0.2.0 包不能代表 Rust 版本。

桌面端默认只显示一个原创 Airstep 图标。展开后提供短文本输入、结果、预演状态、显式确认、停止和完整面板入口。收起时撤销当前任务，双 Esc 锁定，显式解锁后才能继续。用户可以直接停止或退出，不必等待推理完成。

## 分期与边界

1. 增加无第三方 crate 的 Rust 桌面进程。它管理生命周期、操作状态、一次性确认和中断。用匿名管道管理本地 Python 子进程。异常断开或关闭时废止授权。禁止把用户输入拼成命令行或脚本。
2. 通过系统原生控件适配 macOS 菜单栏、Windows 通知区和 Linux 托盘。默认不打开网页，不自动请求系统权限。Linux 缺少托盘宿主时说明环境要求，保留原入口。
3. 原生面板复用 Session 的文字问答、动作预演和单步确认。语音、屏幕和模型自动操作继续在按需打开的完整面板使用。两个入口共用安全门。未共享画面时，模型不能取得自动执行授权。真实操作依然要求显式 --drive 和用户 F8。Wayland 不启用真实输入。
4. 分层验收。离线验证状态机、协议、过期响应、取消、子进程退出和旧功能。实际平台验证分别记录，编译、模拟回调和真机点击分开。未经许可不下载目标标准库、SDK 或依赖。
5. 后续独立迁移媒体、执行器和打包，逐项对照旧版验证后再考虑移除 Python 或浏览器依赖。

## 本轮检查

开发机为 macOS ARM64。已有 Python 3.12 项目环境、系统 Python、Clang、Swift、Node 和 Chrome。初查 PATH、Homebrew 和常规缓存未发现 Rust。没有可直接运行的 Windows、Linux 目标桌面或其原生构建环境。未启动虚拟机，未变更权限。

经用户许可，从 [Rust 官方分发站](https://static.rust-lang.org/) 取得 rustup-init，核对官方 SHA-256 后，仅在忽略的 `build/rust/` 中配置稳定版最小工具链。实际为 rustc、Cargo 1.100.1 和 aarch64-apple-darwin 的 rust-std。未改动系统 PATH、Shell 配置或凭据。Cargo.lock 只有本项目。没有安装第三方 crate、交叉目标或其他平台 SDK。

## 使用开发版

在当前 Mac 上，直接打开 `build/desktop/Airstep.app`，或在项目根目录运行下列任一命令。第一条用本机项目工具链编译并启动。第二条使用已构建的应用并直接展开面板，便于菜单栏空间不足时使用。

```sh
desktop/local.sh run --locked --offline
build/desktop/Airstep.app/Contents/MacOS/Airstep --show
```

- 默认只有图标。macOS 点菜单栏的 A 标记，Windows 左键点通知区图标，Linux 从指示器菜单选择“展开或收起 Airstep”。Windows 右键直接停止，Linux 菜单也有停止项。
- 输入“现在几点了”或“向下滚动；press tab”。按回车或点发送，查看回复或动作列表。默认仅预演。点“停止”或按 Esc 取消。原生面板有焦点时一秒内两次 Esc 锁定该面板，点“解除锁定”恢复。浏览器仍用“清空对话”解除自己的锁。锁定范围是各自界面，停止会撤销共享会话的授权。
- 点“语音与屏幕…”将操作转交给浏览器。只在该入口使用语音对话、屏幕共享、自动计划及视觉复核。点“收起”或再次点图标隐藏已展开的原生面板时会停止任务。点“退出”结束本次桌面服务。网页通过轮询接收停止通知，后台页面可能有延迟。停止不能撤回已发出的数据或动作。
- 可沿用 [README](../README.md) 的 `--port`、`--model-port`、`--model`、`--stt-port`、`--stt-model`、`--drive` 和 `--auto` 参数，使用 Cargo 时放在 `--` 后。真实输入需要已有的 pynput、受支持的桌面会话和相应权限。仅开启 `--drive` 不会自动发出输入。原生面板只允许符合规则的单步直接指令进入确认。确认限时 30 秒，此后需要移到目标、松开修饰键并在 15 秒内按下和释放 F8。F8 也会传给前台应用。自动计划还需要本机模型、共享画面和整份计划的明确确认。
- 源码模式优先选择项目 `.venv`。打包目录不含 Python，默认在运行环境中查找 `python3` 或 Windows 的 `python.exe`。可用 `AIRSTEP_PYTHON` 指定已有解释器的绝对路径。Python 须为 3.9+。未找到解释器时桌面端可能直接退出，请从终端查看错误。

## 平台与构建

| 平台 | 实现及已有环境要求 | 本轮产物 |
|---|---|---|
| macOS | Rust 配合 Objective-C AppKit 视图，NSStatusItem 和 NSPanel。构建需 Clang、ar 和 macOS SDK。部署下限配置为 12.0，未测最低版本或 Intel | 本机 ARM64 开发用 .app，未做发行签名、公证或系统安装 |
| Windows | Rust 直接调用 Win32 和 Shell_NotifyIconW。需 Windows Rust 工具链及匹配的链接器、系统库和桌面会话 | 只有源码和目录生成逻辑，未生成 Windows 二进制 |
| Linux | Rust 绑定 GTK 3、GDK、GObject 和 GLib。需要图形会话及可用托盘宿主。优先 Ayatana AppIndicator 或 AppIndicator 3，X11 可回退 GtkStatusIcon。桌面缺少宿主时图标可能不可见。Wayland 不允许真实输入 | 只有源码和目录生成逻辑，未生成 Linux 二进制 |

其他开发机应在对应系统使用已有的 Rust 和原生工具链。从仓库根目录构建与暂存，Windows 把最后一行的解释器换为已有的 `python.exe`，并为二进制路径补上 `.exe`。

```sh
cargo test --manifest-path desktop/Cargo.toml --locked --offline
cargo build --manifest-path desktop/Cargo.toml --release --locked --offline
python3 -B desktop/package.py desktop/target/release/airstep-desktop
```

本机专用脚本将产物放在不同的目标目录。重新构建本地 .app 可用下面两条命令。

```sh
desktop/local.sh build --release --locked --offline
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
```

`desktop/package.py` 按运行系统将二进制、服务代码和前端资源放到 `build/desktop/`。Windows 入口为 `Airstep/Airstep.exe`，Linux 为 `Airstep/airstep-desktop`。这是开发目录，不包含安装器、模型、虚拟环境或任何系统授权。

## 进程和安全边界

- `desktop/src/main.rs` 管理子进程、参数白名单和消息循环。`state.rs` 维护启动、空闲、请求、待确认、执行、锁定及断开状态。接收回复时检查请求序号与状态。取消后丢弃迟到结果，确认只能消费一次，断开服务后禁止继续操作。
- `airstep/desktop_pipe.py` 使用标准输入输出传递单行消息。确认票据留在 Python 服务中，网页链接只由服务交给浏览器。推理和执行在工作线程中进行，停止不必等模型返回。管道关闭时清理会话。网页沿用回环地址、随机令牌及来源校验。
- 两个面板共用同一 Session，新请求可能使另一个面板的旧确认失效。服务在执行前再次检查票据与有效期。模型回复只能作为文本显示，不能生成协议消息。原有风险拦截、动作白名单、F8、接管监听和视觉验证仍由 Python 执行。

## 2026-12-15 验收

本机 macOS 27.2.1 ARM64。下表按实际操作范围记录。自动化通过只覆盖表中列出的步骤。

| 验收项 | 标准与本次操作 | 结果和证据 |
|---|---|---|
| Mac 开发包 | 构建、核对可执行文件和 Info.plist，从包内以 `--show` 启动 | **通过，真机**。Mach-O arm64，plutil 返回 OK。看到了原生小面板、时间回复和仅预演标记，调整后停止与收起按钮已分开 |
| Mac 中文输入 | 在界面输入“向下滚动；press tab”应显示两步 | **部分验证**。第一次界面输入只看到 press tab。补齐编辑快捷键并调整输入框后，原生控件自动提交能显示两步。再次手动粘贴时窗口内容已改变，未确认普通输入法和粘贴流程 |
| 菜单栏与面板 | 启动时没有展开窗口，点击图标可切换，能回复、拦截风险指令、锁定、解锁及退出 | **通过，Mac 原生 UI 自动化**。测试通过 AppKit 控件动作触发，使用真实 Rust 和 Python。未独立验证用户从系统菜单栏物理点击图标 |
| 确认与停止 | 单步在预演下无确认按钮，启用驱动后出现确认，停止后按钮消失 | **通过，Mac 原生 UI 自动化**。两种启动模式均通过。没有点真实执行确认或按 F8 |
| 确认失效与旧响应 | 过期、重复、停止后或来自上一轮的确认不得执行。断开管道清理服务 | **通过，技术测试**。Rust 共 7 项，包括真实 Python 子进程。Python 回归在 3.9.6 和 3.12.15 下各 50 项，覆盖 HTTP 停止和管道 EOF。执行器与推理延迟用替身测试 |
| 完整面板 | 仅在显式请求时打开网页，语音、共享、自动计划与验证可用，桌面停止释放资源 | **模拟通过**。浏览器启动调用用替身检查。Chrome 无头测试覆盖 5 种宽度、模拟语音、合成画面、模拟两步计划与 4 次新帧请求。另从标准输入发送 stop，观察模拟麦克风、朗读、共享都结束。未实测从原生按钮唤起默认浏览器的全过程 |
| 真实媒体及执行 | 真机语音往返、真实共享、本机模型逐步核验、F8、键鼠接管与前台窗口保护 | **未验证**。需自愿授予相应权限、可用的媒体设备与本机模型、隔离的测试窗口。未修改权限或凭据 |
| Windows / Linux | 各自在目标环境编译、链接、测试托盘、面板、媒体、确认、中断和退出 | **未验证**。仅在 Mac 上用 rustc 输出元数据检查适配模块的语法与类型。没有验证目标 ABI、系统库、桌面或权限行为 |
| 安装与发布 | 对应系统安装、启动、卸载 | **未完成**。三种目录结构已用占位文件模拟检查。只产出 Mac 本地 .app，未制作新版安装器，未做跨平台安装验收 |

### 复测命令

以下从项目根目录执行。两次 `native-test` 会短暂显示原生面板并自动关闭，仅限测试构建。第二次要求已有 pynput。测试不会按 F8 或执行真实输入。浏览器测试使用已有 Node 和 Chrome。

```sh
desktop/local.sh test --locked --offline
desktop/local.sh run --locked --offline --features native-test
desktop/local.sh run --locked --offline --features native-test -- --drive
python3 -B -m unittest discover
.venv/bin/python -B -m unittest discover
node --check airstep/web/app.js
PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_SIMULATION=1 PYTHON=.venv/bin/python node tests/browser.mjs
mkdir -p build/adapter-checks
build/rust/rustup/toolchains/stable-aarch64-apple-darwin/bin/rustc --edition=2021 --emit=metadata --out-dir build/adapter-checks desktop/check_adapters.rs
```

### 修复与复测

网页停止后到达的旧确认现在会被拒绝，管道仍可处理下一轮。Linux 启动文件改名为 `airstep-desktop`，避免与服务目录重名。Mac 上曾出现服务已停但事件循环仍在等待的情况。在退出时主动唤醒 AppKit 后，按预演、逐步确认、逐步确认、预演的顺序重跑原生测试，四次正常退出，耗时分别为 1.98、1.33、1.33、1.34 秒。最后重新构建不含测试功能的开发包。
