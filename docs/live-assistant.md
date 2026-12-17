# Airstep 0.3.0-dev 使用与验收

> 历史记录。现行版本的图标、原生语音、控制权限、构建与验收见 [0.5.3 记录](computer-use.md)。以下命令和测试结论对应当时的开发版本。

2026-12-16。当前交付是 macOS ARM64 本地开发版。默认只预演。尚不具备正式生产发布条件。

## 在当前 Mac 上使用

直接打开 `build/desktop/Airstep.app`，点菜单栏的 A 标记。若菜单栏空间有限，可从项目根目录执行下列命令直接展开。应用需要已安装的 Python 3.9+。如 Finder 找不到适用的解释器，可用第二条命令。每次只运行一个实例。

```sh
build/desktop/Airstep.app/Contents/MacOS/Airstep --show
AIRSTEP_PYTHON="$PWD/.venv/bin/python" build/desktop/Airstep.app/Contents/MacOS/Airstep --show
```

1. 输入“现在几点了”或“向下滚动”。在直接滚动后的 45 秒内说“再来一次”或“再多一点”。后者保留方向，幅度为一格。每次重新走授权流程，停止后忘记上次方向。
2. Mac 应用内点麦克风，阅读说明后自行决定是否授予麦克风及语音识别权限。仅使用设备支持的本机普通话听写，最长 20 秒。再次点麦克风结束输入，识别完成后提交并朗读。拒绝时可继续打字。命令行二进制缺少应用权限描述，请使用 .app 或网页。
3. 点“语音与屏幕…”进入完整面板。浏览器语音识别可选“连续对话”，明确同意后按轮收听和朗读，最多 5 轮。转写中单独的停止词可取消，其他临时文字不触发操作。未听清、等待确认、切换到后台、停止或锁定都会中断循环。指定 HTTP 转写服务时每次主动录制一句。浏览器识别和朗读可能使用厂商服务，独立于对话模型设置。
4. 在用户批准的窗口中共享画面。Mac 桌面版输入“读屏”或“找到 搜索”。本机 Vision 最多识别 100 行，显示前 30 行结果，最多标出 8 个匹配。识别结果不进入对话模型、历史或自动朗读。匹配为行级，可能误识别。普通坐标点击预演也会显示静态位置标记。停止或新问题会移除上轮标记及识别清单。
5. 在网页“模型与服务”选择可用服务。切换时清空上下文、停止共享。设置影响同一个桌面进程内的两个入口，退出后失效。保存只校验配置，不主动发请求。其他旧页面需刷新。使用单个标签页。真实输入模式锁定服务配置。
6. 原生面板收起取消任务。Esc 取消，聚焦时一秒内双 Esc 锁定对应界面。停止会撤销待确认动作，无法撤回已发出的请求、输入或费用。网页依赖约 700 毫秒轮询接收托盘停止，后台节流可能延长延迟。语音停止需要识别器正在监听，执行期间请用 Esc、接管或停止按钮。

## 模型与隐私

下表列出启动参数 `--provider` 的可选值。CLI 使用已有登录，云端读取启动进程已有的环境变量。无需把密钥填入网页、命令参数或仓库。Finder 启动的应用可能没有终端环境。没有设置时请保留内置指令。模型名应与相应服务实际提供的名称一致。

| 值 | 目标 | 授权来源和限制 |
|---|---|---|
| local | 127.0.0.1 上的兼容服务 | 默认没有服务。设置端口和模型名后可接收共享帧，服务自身可能转发数据 |
| codex | [Codex CLI 非交互模式](https://developers.openai.com/codex/noninteractive/) | 已有登录，模型名可留空，文字 |
| claude | [Claude Code CLI](https://code.claude.com/docs/en/cli-reference) | 已有登录，模型名可留空，文字 |
| openai | api.openai.com | OPENAI_API_KEY |
| anthropic | api.anthropic.com | ANTHROPIC_API_KEY，Messages 协议 |
| gemini | generativelanguage.googleapis.com | GEMINI_API_KEY，generateContent 协议 |
| deepseek | api.deepseek.com | DEEPSEEK_API_KEY，本适配器只发文字 |
| qwen | dashscope-intl.aliyuncs.com | DASHSCOPE_API_KEY，国际站 |
| openrouter | openrouter.ai | OPENROUTER_API_KEY，中转服务可能再转交上游 |
| custom | AIRSTEP_API_BASE 所指定的 HTTPS 基址 | AIRSTEP_API_KEY，基址含版本路径，程序追加 /chat/completions |

这里将“OpenAPI”按常见的 OpenAI 兼容 HTTP 调用实现。除单列的两种原生协议外，云服务使用 Chat Completions。未实现任意 OpenAPI 规范导入。云端主机和凭据名不能从网页自由指定。只使用 HTTPS，不跟随重定向。不同模型对多图、中文、结构化 JSON 的支持各异。

CLI 每轮在临时工作目录启动新进程，使用标准输入传文字。Codex 指定只读、禁用若干工具及忽略用户配置，Claude 指定空工具集和隔离的 MCP 配置。CLI 若依赖个人代理、插件、环境密钥或自定义路由，可能无法使用。程序寻找 PATH、用户 .local/bin 及 Mac 常见路径中的可执行文件。Windows 只查找 .exe。只选择可信客户端，客户端仍可使用自身登录、网络和诊断机制。不会把截图作为 CLI 附件或代替用户点击。命令超时 60 秒，停止会尝试终止当前 CLI 子进程。已送达服务的请求可能继续处理。

切换到外部服务前需确认数据去向。启动参数选择外部服务表示允许外发开放问题、系统指令和最多四轮模型上下文。云端默认禁发截图，另选截图开关或显式传 `--allow-images` 才能发送单帧提问或双帧验证。语音转写单独路由。若不能接受外发，不要启用这些选项或浏览器语音。

```sh
build/desktop/Airstep.app/Contents/MacOS/Airstep --show --provider codex
build/desktop/Airstep.app/Contents/MacOS/Airstep --show --provider claude
build/desktop/Airstep.app/Contents/MacOS/Airstep --show --provider openai --model MODEL_ID
```

示例仅在用户准备好并接受相应数据流后运行。默认不启用执行。使用本机模型、语音转写或真实键鼠前请先阅读 [使用指南](guide.zh-CN.md) 的安全边界。

## 与参考项目的对照

参考 [Freefall 的规划循环](https://github.com/walidboulanouar/freefall/blob/main/src/freefall/brain/loop.py) 和 [PastAGI 的延迟分析](https://pastagi.com/engineering/openai-skydive-latency-teardown/)。Airstep 保留独立实现，未引入其安装脚本、模型密钥或代码依赖。

- 快速指令、风险检查和中断先在本地处理。规划器返回整份 JSON，原生面板和网页共用一次性授权。每次最多六步，自动执行仅限获批的滚动和导航键。确认窗口 30 秒，移到目标并按 F8 的时限 15 秒，计划总时限 150 秒。自动执行要求视觉模型和共享源。模型不具备独立授权能力。
- 主动共享期间，页面约每 100 毫秒检查一次 64×36 RGB 缩略图，不持续上传。用户提问或接到单次验证请求才编码 JPEG。执行前要求画面推进并与基线匹配，执行后等待变化与稳定，画面冻结、共享变化、票据或新帧序号无效会停止。共享窗口和前台应用的对应关系仍需人工核实。
- 界面显示取帧、处理、合计耗时，成功的视觉执行另列预检、派发、等待画面和核验时间。等待画面包含采样和传输。没有拆分云端预填充和解码时间，没有真实速度倍数或成本结论。计时记录在页面内。
- 暂无持续音视频模型流、说话中并行派发、后台跨应用点击、任意键鼠控制或失败自动重试。安全确认、前台接管和实测范围参见 [桌面端迁移记录](rust-desktop.md)。

## 本轮验收

| 验收项和标准 | 实际操作与证据 | 状态 |
|---|---|---|
| Mac 原生窗口可交互，默认无输入 | 以 --show 启动本地 .app，经应用界面输入“向下滚动”“再多一点”，看到 scroll -3 和 scroll -1。停止后要求重新指定方向。混合中英文指令返回两步 | 真机通过上述步骤 |
| 语音使用前先说明 | 打开原生麦克风说明，点取消，回到可输入状态。未申请系统许可 | 取消流程真机通过，实际识别和发声未验证 |
| 图标、确认、锁定和退出 | 两次原生控件自动化分别运行预演和 --drive。出现确认时取消，没有按 F8 | Mac 原生自动化通过，未测试真实键鼠 |
| 本机文字识别能标记目标 | AppKit 生成“AIRSTEP 搜索”图片，Vision 返回文字及边框。Chrome 合成媒体输入另一张图，经打包二进制识别并在网页标注 | 真实 OCR 通过，输入是测试图 |
| 网页语音、设置和指引 | Chrome 五种宽度检查、拒绝未授权外发、清空设置、朗读结束后第二轮听取、临时停止词、位置标记清理 | 浏览器自动化通过，音视频为模拟 |
| 两步执行与中断 | 模拟模型和驱动，四个新帧请求，两个视觉结果，管道停止释放模拟媒体。最初因画面未稳定被安全门拦截，改为先等待测试图稳定。RGB 检测后一次复测等待画面 223 和 222.5 ms | 模拟通过，无真实应用性能结论 |
| 本机接口和云厂商 | 临时回环 HTTP 服务收到了规划请求。两种 CLI 和七种云配置检查请求结构、图片授权、错误隐藏和取消 | 本机 HTTP 测试服务通过，云端为模拟 |
| Codex 实际应返回 JSON | 现有 0.164.0 的唯一获准请求仅提供固定算术文本，无截图和项目数据。60.01 秒超时终止，未重试，根因未确定 | **失败**，需另行授权才能复测 |
| Claude Code、云模型、真实任务闭环 | 未找到 Claude 可执行文件。没有配置或使用云端密钥，没有采集真实桌面、录音或发送真实键鼠 | 未验证，需可用客户端、受信模型、用户授权和隔离测试环境 |
| 默认浏览器交接 | 在 Mac 界面点“语音与屏幕…”，原生窗口收起。工具无法访问默认浏览器对应标签页，完整页面另用 Chrome 隔离测试 | 部分验证 |
| 构建与安装 | macOS ARM64 构建、ZIP 完整性、PKG 展开逐文件比对、SHA-256 及 plist 检查通过。没有安装应用 | 本地构建通过，未发行签名、公证或安装 |
| Windows、Linux | 仅 Mac 主机 rustc 元数据检查。已补充各目标的 CI 命令，未运行远程工作流 | 未在目标平台编译、运行或安装 |

## 离线复测和构建

以下命令供当前开发机使用。真实模型测试不会随测试套件发出。语音、媒体及系统输入测试使用替身。原生控制测试会短暂打开本应用窗口。运行 --drive 的测试要求原有项目环境已具备 pynput。

```sh
python3 -B -m unittest discover
.venv/bin/python -B -m unittest discover
desktop/local.sh test --locked --offline
desktop/local.sh run --locked --offline --features native-test
desktop/local.sh run --locked --offline --features native-test -- --drive
desktop/local.sh build --locked --offline --release
python3 -B desktop/package.py build/rust/target/release/airstep-desktop
python3 -B desktop/distribute.py build/rust/target/release/airstep-desktop
(cd dist/desktop && shasum -a 256 -c *.sha256)
PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_SIMULATION=1 PYTHON=.venv/bin/python node tests/browser.mjs
AIRSTEP_VISION="$PWD/build/desktop/Airstep.app/Contents/MacOS/Airstep" PYTHON=.venv/bin/python node tests/browser.mjs
```

Python 3.9 和 3.12 各通过 67 项，Rust 通过 7 项。暂存目录为 `build/desktop`。分发脚本按主机生成 Mac ZIP 和 PKG、Windows 便携 ZIP 或 Linux tar.gz。Windows 与 Linux 尚无本轮实际产物或新版系统安装器。所有包仍需现成 Python 和浏览器。不要用旧版 0.2.0 安装包验证本分支。正式发布还需目标系统全流程实测、可信签名、安装升级与卸载测试、真实模型和设备验收。
