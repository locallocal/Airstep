<p align="center">
  <img src="desktop/assets/Airstep.png" width="112" height="112" alt="Airstep 标志">
</p>
<h1 align="center">Airstep</h1>
<p align="center">用语音操作桌面。</p>
<p align="center">
  <a href="README.md">English</a> · 简体中文 · <a href="docs/guide.zh-CN.md">使用指南</a> · <a href="docs/streaming-0.7.md">验收记录</a>
</p>

> “打开浏览器，搜索太空新闻。”

Airstep 让视觉模型逐步选择操作，并根据新画面核对结果。在 Mac 上，小表情跟随鼠标，顶部悬浮条显示当前指令。移动、点击、拖动和滚轮本身不会中断任务，按 Esc 可以停止。

**v0.7.0 · 实验版。** 目前仅在 Apple 芯片 Mac 上测试了部分桌面流程。Windows 和 Linux 适配器尚未在对应系统验证。真实语音控制与实时模型连接 仍待端到端实测。

桌面端可由模型选择输入框并写入原话。详见[平台限制与输入验收](docs/input-engine.md)。

## 在 macOS 上启动

需要 macOS 14+、Python 3.9+、Rust 1.74+、Apple 命令行工具和支持图片的视觉模型。在项目根目录运行以下命令，构建应用并打开设置，监听保持暂停。

```sh
cargo build --manifest-path desktop/Cargo.toml --release --locked --offline
python3 desktop/package.py desktop/target/release/airstep-desktop
open build/desktop/Airstep.app --args --settings
```

1. 选择本机视觉服务、已登录的 Codex CLI 或云服务。云服务 API Key 可保存到钥匙串，留空即可复用。
2. 将听写语言设为**普通话**，核对共享选项，点击**应用并启动监听**。
3. 查看系统权限提示后，试说上面的指令。重启后保留上次应用的配置和共享选择，默认暂停。在菜单栏选择**恢复监听**即可继续使用。

**停止操作**可以说“停止”、点击悬浮条红键、右击菜单栏阶梯图标，或按 **Control + Option + 句点**。退出时点击菜单栏阶梯图标并选择 **退出 Airstep**。

## 使用前须知

- Mac 的**屏幕共享**使用鼠标所在显示器的全屏画面，切换空间后跟随更新。触发任务后，转写和全屏画面可能发送给所选模型，包括其他可见窗口。开启监听后默认直接说话。旁人说话也可能发送给模型、触发操作并计费。Mac 可在设置中改用唤醒词或按住说话。请避开敏感画面。
- Mac 的**[实时模型](docs/live-models.md)**可选 Gemini Live 和 Duplex、千问 Omni、豆包 Seed、本机 MiniCPM-o、OpenAI Realtime 和 GPT-Live 1.2。GPT-Live 每步桌面决策另行调用 GPT-5.4 mini，单独计费。单独同意后会发送麦克风原声，包含触发前最多 0.6 秒的音频。Airstep 保持静音。Codex 只接收转写和图片。
- **普通操作无需确认。** 将访达中选定的单个符合条件的文件移到废纸篓，默认需要在 15 秒内手动确认。停止无法撤回已发出的操作。

如需输入文字并预览操作，可运行 `python3 -m airstep --open`。独立网页端、各平台设置及测试方法见[使用指南](docs/guide.zh-CN.md)。
