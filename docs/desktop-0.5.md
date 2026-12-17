# Airstep 0.5.2 使用与验收

> 历史版本记录。现行原生端已移除内置动作匹配。当前命令、时延及测试见 [0.5.3 验收](computer-use.md)。以下步骤仅对应旧版源码。

2026-12-16，macOS ARM64。本地构建，未正式发布。本次测试期间系统安装的 0.5.1 与此构建不同。下文的验收只针对 0.5.2，不沿用早期版本的界面测试。

## 使用 Mac 版

1. 退出旧版，双击本地构建的 `build/desktop/Airstep.app`，也可自行打开 `dist/desktop/Airstep-0.5.2-Darwin-arm64.pkg` 安装。ZIP 解压后可直接找到应用。只有应用本地临时签名，未做 Developer ID 发行签名、公证或安装器签名。若系统阻止，请勿绕过。升级后可能需要重新确认权限。
2. 启动时应用自动申请语音识别和麦克风。自行决定是否允许。授权并开始设备端识别后，macOS 14+ 会尝试开启屏幕录制，按鼠标位置采集一块显示器的完整画面。需要关闭画面采集时给可执行文件传 `--no-screen`。传 `--no-mic` 同时禁用这两项。首次使用请先收起私密窗口。
3. 小图标允许鼠标穿透。睁眼表示采集，闭眼表示暂停，橙色表示等待确认。麦克风检测到声音时，眼睛变成青绿色并轻轻跳动。开启系统“减弱动态效果”后只变颜色。颜色代表声音强度超过阈值，不保证识别成功。点菜单栏 A 可以看到当前输入与转写状态。图标静止时检查是否暂停、系统输入设备及普通话识别语言。短提示只显示文字。点菜单栏 A 选择普通话或美式英语、打开模型设置、暂停、恢复或退出。设置页不显示指令框，打开后需手动恢复监听。单独启动的 Python 网页工具保留文字功能。无需键入命令即可使用原生端。
4. 试说“现在几点了”“找到 搜索”“向下滚动”或“下一页”。前两项需要相应服务。时间由本地服务处理，查找使用最近画面中的唯一匹配文字，只做标记。说“点击搜索”会尝试定位前台窗口中唯一、启用的同名辅助功能按钮。支持的名字仅限少数导航操作。普通“单击”作用于指针下的位置，需自行确认后果。不要在密码、支付、发送或删除界面使用。
5. 键鼠控制需要辅助功能及输入监控权限。30 秒内核对提示，按 Control + Option + 回车确认。快捷键不可用时用菜单栏确认。15 秒内移到目标窗口，移动鼠标，松开修饰键，按下并松开 F8，部分键盘需 Fn。F8 也传给前台应用。交接时可按 Esc 取消。松开后留 0.8 秒供接管。点击、方向键和制表键须逐次确认。滚动或翻页的确认还允许在同一窗口 90 秒内继续用语音导航最多 8 次。此时“向下滚动”“下一页”等完整短语稳定约 48 毫秒即可触发，其他导航说法仍等待约 240 毫秒，可能早于说完，事后纠正无法撤回。手动接管、窗口核对失败或停止会中止连续操作。
6. 说“停止”、右键点菜单栏 A，或按 Control + Option + 句点停止。1 秒内按两次该快捷键锁定，从菜单栏解锁。Control + Option + 空格切换暂停和恢复。全局快捷键依赖系统注册成功。停止会关闭采集、丢弃待执行请求和当前帧，已发送的内容及已执行的操作无法撤销。
7. 开放问题用“助手，……”开头，核对转写后在 15 秒内确认发给当前服务。未选择模型时仅有内置功能。语音识别要求设备支持相应语言，不保存音频文件。全屏使用 ScreenCaptureKit 流，目标上限 30 帧/秒，画面静止或流不可用时每 650 毫秒检查是否需要补帧。保留最新缩小帧与变化摘要供本机识别，不自动把全屏画面交给模型。变化检测不能证明目标完成。共享图片给模型、模型计划的批准与多步复核仍在[单独的网页工具](guide.zh-CN.md)中进行。模型不能自行批准操作。

### 打开文件夹和浏览器

说“打开目录”“打开文件夹”或“打开访达”默认打开个人主目录。也可说“打开桌面”“打开下载文件夹”“打开文稿”“打开图片”“打开音乐”“打开影片”“打开应用程序”。只接受内置目标，其他目录、任意路径、网址或组合操作会被拒绝。打开目录时，请在最终转写后核对目标，30 秒内按 Control + Option + 回车确认一次，或按 Control + Option + 句点取消。这里直接调用系统启动接口，不需要输入监控、辅助功能或 F8。确认后已提交系统的打开请求不能撤回。

“打开浏览器”是免确认的特例。仅当最终转写完整匹配直接指令时执行一次。Mac 请求系统默认浏览器打开固定的 `about:blank` 空白页。浏览器不支持时回退到激活应用。Windows 和 Linux 直接调用系统默认浏览器。环境里其他人说出同样的指令也可能触发此操作。无需使用时请暂停监听。模型回复、画面文字和中间转写均不能触发自动打开。

右键点菜单栏 A 只会停止操作。彻底退出需左键点顶部菜单栏 A 并选择“退出 Airstep”。要试新构建请先退出旧版。性能数据、测试边界和复测方法见[响应延迟记录](latency.md)。

## 平台差异和构建

完整本地服务需要已有 Python 3.9+。Mac 默认启动找不到 Python 时仍有有限的本机直接控制。Mac 语音请用带权限说明的 .app。其他平台适配使用系统组件，未在对应系统实测。

- macOS 使用 AppKit、Speech、AVFoundation、ScreenCaptureKit、Vision 和辅助功能。需要已有 Apple SDK、Clang、codesign、pkgbuild 和 pkgutil。Mac 全屏识别需要 macOS 14+。
- Windows 使用 Win32 托盘、PowerShell 和 System.Speech，需要兼容的默认听写引擎。Ctrl + 回车确认，Esc 停止。MSVC 构建内嵌图标。ZIP 和用户级 Setup.exe 需在 Windows 上生成，后者还需要 Go。
- Linux 需要 GTK 3 及托盘宿主。语音需已有 /usr/bin/arecord，启动时提供 `--stt-port` 和可选 `--stt-model`。每段 6 秒的 WAV 在内存中交给指定本机服务，服务可能联网。F9 确认，Esc 停止。生成 tar.gz 和 DEB，后者需要 dpkg-deb。Wayland 没有真实键鼠驱动。
- Windows 和 Linux 只处理完整的内置语音指令，停止后可能需重启。已有 pynput 和支持的桌面环境才能启用受控输入。两者尚未实现 Mac 的原生全屏跟踪、连续导航和增量识别。

在已具备相应工具链的目标系统，从项目根目录执行。Windows 将最后一行的 python3 改为 python，二进制名加 .exe。产物与校验文件在 dist/desktop。

```sh
cargo test --manifest-path desktop/Cargo.toml --locked --offline
cargo build --manifest-path desktop/Cargo.toml --release --locked --offline
python3 -B desktop/distribute.py desktop/target/release/airstep-desktop
```

本机复测用以下命令。native-test 禁用真实采集与热键注册，使用注入事件。窗口检查只读取所启动进程的窗口尺寸并终止该测试进程。Chrome 使用临时配置和模拟媒体。

```sh
python3 -B -m unittest discover
desktop/local.sh test --locked --offline
desktop/local.sh run --locked --offline --features native-test
desktop/local.sh run --locked --offline --features native-test -- --drive
desktop/local.sh build --locked --offline --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/distribute.py build/rust/target/release/airstep-desktop
clang -fobjc-arc -framework AppKit -framework CoreGraphics desktop/tests/windows.m -o build/check-windows
build/check-windows "$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep"
PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_SIMULATION=1 PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_VISION="$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep" PYTHON=.venv/bin/python node tests/browser.mjs
(cd dist/desktop && shasum -a 256 -c Airstep-0.5.2-Darwin-arm64.sha256)
```

可单独运行以下检查。它会在本机默认浏览器中实际请求一个空白页，使用模拟转写，无需录音或截屏。

```sh
AIRSTEP_TEST_OPEN_BLANK_PAGE=1 desktop/local.sh run --locked --offline --features native-test -- --no-mic --no-screen
```

## 逐项验收

| 验收标准 | 操作和证据 | 结论 |
|---|---|---|
| Mac 启动只出现图标 | 用 --no-mic 和 --no-screen 启动打包应用，desktop/tests/windows.m 连续采样约 3.2 秒，只有 42 × 42 点窗口 | 通过，Mac 实际启动，未开启传感器 |
| 无按钮、指令框，提示可读 | desktop/tests/native.inc 检查真实 AppKit 视图控件、穿透属性和图标，渲染并检查确认提示、滚动文字和两种图标 | 通过，原生视图技术检查，状态由测试驱动 |
| 菜单设置不带回聊天 | tests/browser.mjs 用 Chrome 打开 /preferences，关闭设置并刷新，检查指令、发送和麦克风控件均不可见 | 通过，浏览器自动化，未实点系统菜单 |
| 不朗读 | 检查打包资源、二进制导入符号和网页合成调用次数，网页为零 | 通过，技术检查 |
| 识别、纠正与中断 | 注入中间结果、最终结果及迟到回调，验证授权前不执行、授权后提前导航一次、改口取消、停止释放帧、双击锁定及解锁 | 模拟通过。真机麦克风、连续听写和全局热键未验证 |
| 访达应用图标 | 访达中看到已安装 0.5.1 的绿色 A。本地旧构建曾显示占位图，更新外层目录时间戳后用 NSWorkspace 复查。打包测试覆盖原路径重复生成 | 访达安装版和本地系统图标检查通过，启动台未单独验收 |
| 麦克风反馈 | 将合成静音及非静音 PCM 送入音量检测，检查状态、动画定时器、停止清理和渲染图 | 合成输入通过，真实麦克风未测 |
| 打开文件夹 | 注入个人主目录和下载目录指令，需确认，取消和重复确认不多派发 | 模拟通过，0.5.2 未实测实际目录 |
| 直接打开浏览器 | 通过原生测试向识别回调注入“打开浏览器。”，无需确认，系统真实启动 Chrome 并切到前台。检查 Chrome 选中的标签实际为 `about:blank`，只派发一次。一次观察耗时 19.6 毫秒，从注入最终转写到检测前台应用 | 模拟转写与真实 Chrome 通过。未测真人说话、其他浏览器及冷启动 |
| 流式视觉复核 | 用 1440 × 900 合成帧走 CoreMedia、VideoToolbox、最新帧合并及核对逻辑，确认旧帧不能作为新动作证据，停止后无旧回调 | 合成帧通过，真实录屏未验证 |
| 风险门与时限 | Rust 16 项、Python 69 项通过。AppKit 中复合输入与删除请求被拒，停止后待确认动作清空 | 技术测试通过。实际 F8、窗口切换、接管、辅助功能单击未验证，需授权及非敏感目标 |
| 全屏、文字定位和复核 | 系统 Vision 识别并标出合成图的 AIRSTEP，模拟帧变化和停止清理 | 合成画面通过。真实多屏、录屏权限和操作效果未验证 |
| 模型规划与执行 | Chrome 模拟模型和驱动，确认两步计划，检查四次取帧。此前一次获准 Codex 请求超时，未复试 | 模拟通过。Codex 真调用失败，Claude Code、云服务及真实模型闭环未验证，需可用服务与相应许可 |
| Mac arm64 PKG | pkgutil 展开逐文件核对，SHA-256 校验通过 | 包检查通过。0.5.2 安装、升级、卸载未验证 |
| Mac arm64 ZIP | 解压后与本地 .app 逐文件比对，codesign 严格检查及 SHA-256 校验通过 | 包检查通过。未在其他机器试用 |
| Windows 托盘、语音、控制、ZIP、Setup.exe | Mac 上仅做 Rust 适配器类型及图标资源测试，含打开目标代码 | 各项未验证，需 Windows 构建、安装和真实设备测试 |
| Linux 托盘、语音、控制、tar.gz、DEB | Mac 上仅做适配器类型与打包逻辑测试，含打开目标代码 | 各项未验证，需 Linux 桌面、音频与转写服务、X11、原生打包工具 |

尚需完成其他平台的原生功能对齐、长时间运行与恢复测试、真实服务端到端验收、发行签名与公证。当前没有生产发布结论。
