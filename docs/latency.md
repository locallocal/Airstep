# Airstep 0.5.1 响应延迟记录

> 历史版本记录。现行原生端已移除内置动作匹配。当前命令、时延及测试见 [0.5.3 验收](computer-use.md)。以下步骤仅对应旧版源码。

> 本文记录 0.5.1 的性能基线。0.5.2 将打开浏览器改为自动请求空白页，复测见[新版验收记录](desktop-0.5.md)。

2026-12-16，macOS ARM64，本地 release 构建。下表按阶段分别计时。没有测量从麦克风收到声音到目标应用完成任务的总时间。

## 参考资料如何影响实现

- [OpenAI 的 Skydive 介绍](https://openai.com/index/meet-skydive/)区分了看见画面变化后点击的速度和完整任务耗时。其技术说明描述了持续视频与直接音频输入。Airstep 使用本机 Speech 转写和本地视觉流，没有复现其端到端多模态模型，不能套用其倍数。
- [Freefall](https://github.com/walidboulanouar/freefall)把可直接解析的指令从模型规划中分离，保留安全门。[FrameGate.swift](https://github.com/walidboulanouar/freefall/blob/main/app/Sources/FreefallClient/FrameGate.swift)说明过稀的亮度采样可能漏掉局部变化。[OpenTarget.swift](https://github.com/walidboulanouar/freefall/blob/main/app/Sources/FreefallCore/OpenTarget.swift)将打开目标分类。Airstep 选择更窄的固定目录和默认浏览器范围，不传递任意路径、网址或命令。
- [PastAGI 的文章](https://pastagi.com/engineering/openai-skydive-latency-teardown/)拆分观察、模型处理、派发及目标应用响应。文中的示意预算、并行执行及缓存推测不能视为实测。这里优先去掉轮询和串行等待，未提前执行未经确认的动作。

## 对照结果

同一设备、同一测试程序，每项 50 次，单位为毫秒。每列独立排序，P95 取第 48 个样本。人工确认、语音识别、显示器扫描输出及外部服务均不含在表内。测试代码在 [latency.inc](../desktop/tests/latency.inc)。

| 起点至终点 | 0.5.0 P50 | 0.5.0 P95 | 0.5.1 P50 | 0.5.1 P95 | 实际覆盖 |
|---|---:|---:|---:|---:|---|
| 提问时间到本地结果回到原生界面 | 63.24 | 76.99 | 0.42 | 2.66 | 真实 Rust、Python 子进程和本地管道，固定文字请求 |
| 注入转写到 AppKit 完成绘制调用 | 0.74 | 1.21 | 0.27 | 0.37 | 实际视图，不含屏幕显示刷新 |
| 完整短语的中间转写到导航派发入口 | 241.53 | 242.05 | 48.85 | 49.06 | 模拟已有授权及键鼠，不含系统核对与目标响应 |
| 注入“停止”到本地暂停处理返回 | 6.03 | 11.63 | 5.03 | 9.34 | 真实暂停代码，未开麦、未录屏，无需等待设备关闭 |

另在本机用 [launch.m](../desktop/tests/launch.m) 调用了应用使用的 NSWorkspace 路径。指定 /Applications 后观察到访达到前台，用时 56.4 毫秒。激活默认浏览器用时 18.4 毫秒。每项只做了一次，约每 5 毫秒检查一次回调和前台应用标识。没有指定网页，没有读取窗口内容。无法据此确认新窗口出现、目录内容加载完毕或冷启动耗时。

## 改动及限制

1. 以前语音路由不认识“打开”，因而既没有执行，也可能无反馈。现在原生端先解析白名单，最终转写和单独确认后才提交给系统。按住确认不会重复启动，拒绝、超时或停止会丢弃待确认请求。Windows 使用系统已知目录与 HTTPS 默认应用，Linux 使用 GLib 和 GIO。两者只在 Mac 做了适配器类型检查。
2. 服务回包主动唤醒主线程。AppKit 主队列、Win32 窗口消息及 GTK 空闲回调负责更新。保留定时器检查超时与接管。Mac 上停用浮窗系统动画，解决加速后反复切换提示导致的停止延迟回退。
3. 同一窗口已经确认的滚动或翻页可在完整短语稳定 48 毫秒后派发，较短、有歧义的说法仍等 240 毫秒。即使用户后来改口，已经派发的动作也不能撤回。首次 F8 交接、接管宽限、窗口核对、次数和时间上限均保留。点击与打开操作不会从中间转写派发。
4. Mac 的 ScreenCaptureKit 流以 30 帧/秒为上限，繁忙时仅保留最新待处理完整帧。对 192 × 108 亮度摘要判断变化，动作前时间戳不能用作动作后证据。静止或无流时保留截图补帧。30 帧/秒只是配置上限，未测实际帧率。画面变化无法证明任务完成。
5. 目标应用卡顿、模型请求、窗口辅助功能遍历和语音识别都可能超出几十毫秒。Windows、Linux 仍需完整语音结果。最需要补测的是有本人授权的麦克风、真实录屏和键鼠交接，在不同负载下分别统计首次声音、首个可用转写、系统派发、目标窗口变化及任务完成时间。未为测试改变权限或调用计费服务。

## 本地复测

在已有项目工具链的 Mac 上从仓库根目录执行。基准只在 native-test 构建生效，传感器、全局热键和真实点击均禁用。最后重建普通版本，避免后续误打包测试程序。

```sh
AIRSTEP_BENCH=1 desktop/local.sh run --release --locked --offline --features native-test
desktop/local.sh build --release --locked --offline
clang -fobjc-arc -fmodules -framework AppKit -framework Carbon -framework VideoToolbox -framework ScreenCaptureKit -framework CoreVideo -framework CoreMedia -framework CoreGraphics -framework Vision desktop/tests/frames.m -o build/check-frames
build/check-frames
```

以下手动检查会实际打开“应用程序”目录和默认浏览器，结束后尝试将之前的应用恢复到前台。它不关闭已打开的窗口。

```sh
clang -fobjc-arc -framework AppKit desktop/tests/launch.m -o build/check-launch
build/check-launch --open-applications-and-browser
```
