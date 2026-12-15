# Airstep

Airstep 是一个面向 Windows、macOS 和 Linux 的桌面助手原型。Python 进程在本机提供控制面板。用文字或语音提问，听取答复，查看拟执行的动作。默认只预演。当前没有独立安装包或系统托盘。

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

- 对话使用 `http://127.0.0.1:<端口>/v1/chat/completions`。开放问题带最近四轮模型对话，开启共享时附当前 JPEG。服务需要返回兼容的 `choices[0].message.content`，内容为 JSON 字符串，如 `{"reply":"建议向下滚动。","steps":["scroll -3"]}`。有画面时需要支持图片的模型。模型建议始终只预演。
- 语音转写使用 `/v1/audio/transcriptions`，multipart 字段为 `model` 和 `file`。服务应支持当前浏览器录制的 WebM、MP4 或 Ogg，返回 `{"text":"向下滚动"}`。未指定端口时使用浏览器识别，支持情况因浏览器而异。
- 本机 HTTP 适配器不带凭据，不跟随重定向。只连接你信任的本机服务。服务自身可能保存或转发数据。
- **浏览器语音可能联网**。[SpeechRecognition](https://developer.mozilla.org/en-US/docs/Web/API/SpeechRecognition) 可能向厂商发送声音。[SpeechSynthesis](https://developer.mozilla.org/en-US/docs/Web/API/SpeechSynthesis) 优先选匹配的本机声音，没有时使用浏览器默认实现。需要严格离线时关闭朗读，并用文字或确认离线的本机转写服务。
- Airstep 不主动将对话、录音和截图写入磁盘。页面展示的记录与服务器上下文可用“清空对话”清除。令牌存于该标签页的 sessionStorage。服务只绑定 127.0.0.1，校验 Host、Origin 和令牌。请用单一标签页操作，同一进程共享状态。

## 可选真实输入（实验性）

已获同意的本项目 macOS 虚拟环境内有 pynput 1.8.2。其他环境需先取得安装许可，再在项目虚拟环境中按 `requirements-drive.txt` 准备依赖。使用该环境的 Python 执行 `python -m airstep --drive --open`。不要用管理员权限运行。

仅直接指定的单步滚动、导航键和当前位置单击可申请真实输入。**确认前请核对目标、焦点和快捷键冲突。** 程序无法识别光标下是否是付款、发送或删除按钮。

1. 在无敏感内容的测试应用中准备目标。提交一条指令，在 30 秒内点“确认这一步”。确认一次只对应一个动作。
2. 在接下来的 15 秒内切换到目标并移动鼠标，松开修饰键，按下并松开 F8。F8 会传给前台应用，若有冲突请取消。保持静止 0.8 秒。
3. 等待期间全局 Esc 取消，按下 F8 后的鼠标活动或其他按键也会撤销待发动作。监听不可用、未观察到移动与确认、超时均不执行。按键和鼠标按钮在发送后立即释放。系统接收输入不代表目标应用已完成任务。

## 开发与验证

```sh
python -m unittest discover -v
node --check airstep/web/app.js
node tests/browser.mjs
```

Python 测试仅用标准库。最后两项需要已有 Node 22+，浏览器集成测试还需要 Chrome。可通过环境变量 `CHROME`、`PYTHON` 指定可执行文件。浏览器测试使用临时目录和模拟媒体，不读取真实屏幕或麦克风。`CHECK_LOCAL_VOICE=1` 可额外静音探测已有的本机中文合成声音。查看单独输出的状态，模拟测试通过不代表合成探测成功。

详见[架构和 Freefall 调研](docs/design.md)及[各平台验证记录与后续计划](docs/validation.md)。
