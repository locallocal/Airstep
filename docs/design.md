# Airstep 首版设计

## 从 Freefall 学到什么

调研基线为 [Freefall 98e1c32](https://github.com/walidboulanouar/freefall/tree/98e1c3279f3461b33b78219e845ab64a439cf6e6)。
[README](https://github.com/walidboulanouar/freefall#how-it-works) 描述了 macOS Swift 客户端与 Python 服务的分工。README 中的 Windows CLI 属于实验性实现，不能据此推断其他系统的可用性。以下是阅读源码后对 Airstep 做的取舍，代码独立编写。

| 参考路径（相对于上述提交） | 原理 | Airstep 首版 |
|---|---|---|
| src/freefall/capture/gate.py、brain/loop.py | 缩小画面、判断变化，按轮获取最新状态，流式计划串行派发 | 仅在用户共享后按轮抽帧，标记时间和变化。单轮有界计划，模型只能预演 |
| src/freefall/audio/voice.py、app/Sources/FreefallClient/Speech.swift | 分段识别，判断指令是否完整，独立语音合成和打断 | 浏览器一问一答，中间转写仅供查看，开麦打断朗读。另提供本地 HTTP 转写入口 |
| src/freefall/decide/local.py、safety/gate.py | 快速问题与慢规划分开，硬规则优先 | 本地停止、直接动作和风险规则先行，服务端判定，模型无权更改策略 |
| src/freefall/act/executor.py、safety/killswitch.py | 执行前检查中断，清理按键，双 Esc 急停 | 真实操作仅允许一个明确动作，单次 Esc 就撤销本次操作，双 Esc 锁定，操作后无需保留按键 |

## 边界与数据流

```mermaid
flowchart LR
  UI[浏览器文字 / 最终转写] --> Q[本地快速判断]
  S[选择共享源 / 单帧] --> P[可选本机视觉与对话模型]
  Q -->|开放问题| P
  Q -->|直接指令| G[类型与风险检查]
  P -->|仅生成建议| G
  G --> R[预演 / 拒绝 / 待确认]
  R --> T[文字与可打断的朗读]
  R -->|一次性确认 + 物理 F8| D[本机键鼠适配器]
  I[停止 / 接管 / 超时] --> D
  I --> T
```

- Python 标准库进程托管本机页面和策略。每次启动生成随机会话令牌，限制 Host、Origin 和请求大小。只支持一个人使用，状态留在进程与当前页面。
- 三平台使用同一个浏览器协议，屏幕始终由用户选择共享源。浏览器像素无法可靠映射到全桌面，因此模型的坐标只供预演。真实点击以用户手动定位的指针为准。
- 真实驱动是可选边界。Windows 用 pynput Win32，macOS 用 Darwin，Linux 仅 X11。Wayland 无可靠全局监听时拒绝接管。后续可用 Portal RemoteDesktop/ScreenCast 会话单独实现。
- 中断必须能越过正在等待的推理。用会话代数丢弃过期结果，确认票据有时限、一次有效。键鼠监听仅在待执行期间开启，必须观察到鼠标移动与键盘确认；任何失效都应终止。已经送达系统的事件无法撤回。
- 首版不允许模型直接驱动，不使用后台常听，不自动重试输入，不把操作系统接受事件当作任务成功。未来的闭环需引入受信的窗口身份、焦点与敏感字段检查、动作后新帧验证，再扩展自动化范围。
