# Airstep user guide

[Home](../README.md) · [简体中文](guide.zh-CN.md)

Airstep is a desktop assistant for macOS, Windows, and Linux. The native apps take voice commands and respond in text. Voice output has been removed. The separate Python web app still accepts typed commands and defaults to preview mode.

## Rust desktop app (0.7.0, experimental)

The native desktop uses a vision model for each decision. Without an image-capable model and a usable screen frame, it cannot open a browser, search, type or scroll. The separate web preview rules are outside the native control path. Python 3.9+ is required. Screen capture on Mac requires macOS 14+.

On Mac, quit the previous version from the menu bar icon, then open Airstep.app. The click-through face follows the pointer or target control. Airstep starts paused. When listening, it captures the entire display under the pointer. Each task stays on its original display. Moving, clicking, dragging or scrolling alone does not interrupt a task. Keyboard input can interrupt it. A changed target, unsafe focus or failed screen check can still stop the task. Choose a vision model in the menu bar under “模型与服务” (Models and services). To use an existing Codex CLI login, explicitly allow external text and screenshot sharing, save, then resume listening. Listening defaults to direct speech. Nearby speech can also send transcripts and images from the current display to the service, trigger actions and use account quota. On Mac you can select wake-word mode or push-to-talk. Avoid sensitive screens. The native app keeps a Codex app-server process alive and isolates each task in an ephemeral thread. It sends transcripts and per-step images. Microphone audio stays on the device. Real calls have both succeeded and timed out.

**Native settings** open with `--settings`, the Mac menu bar icon, Ctrl+M in the expanded Windows tray panel, or “模型与服务” in the Linux tray. The settings travel over a private pipe. Desktop packages omit web settings assets. On Mac, leave “应用后恢复监听” enabled to start listening when applying settings. The last successfully applied service, model and sharing choices are restored on launch. Changing services resets the sharing switches. Cancel discards unsaved changes.

**Mac console** pauses listening while open. The top row shows the proposed input, model and sharing scope. “检测连接” requests the local `/v1/models` list and measures response time. Image support still needs to be tested. “切断连接” clears the active model without deleting stored keys. Give commands directly in the visible app, even when it is already fullscreen. No window selection is required. To switch apps, name the running application in your request. Switching Spaces refreshes the stream. Only one display and its current Space are shared at a time. Clearing the current frame after a task does not stop ongoing capture or change a provider’s retention policy.

Drag Airbar to move it, or enable the compact badge in “执行与护栏”. Guide mode gives a hint or highlights a supported target without performing the action. For local dictation you can hold Control + Option + Space if available. The red Airbar key stops the task and listening. Where macOS permits global key monitoring, press Esc once to stop or twice within a second to lock.

**API Key** can be entered in “模型与服务” and saved in macOS Keychain, Windows Credential Manager or Linux Secret Service. Leave the field blank to reuse a saved key or enter a replacement. On Mac, OpenAI, OpenAI Realtime and GPT-Live 1.2 share a key. GPT-Live requires both Live and Responses access. Gemini shares a key with both Gemini Live modes. Qwen Realtime uses a separate key per Beijing workspace. There is no need to set `OPENAI_API_KEY` in a terminal. After restarting, choose “恢复监听” in the Mac menu bar, press Ctrl+R in the Windows panel or use the Linux tray. Airstep checks the configuration and requests the saved key only when you apply settings or resume. Linux requires an existing libsecret installation and an available desktop secret service.

On Mac, the model may choose one limited navigation step during an interim transcript. Corrections revoke pending proposals. Typing, submission and deletion still wait for the final transcript. Selecting a [live model](live-models.md) and separately consenting sends microphone audio (including up to 0.6 seconds of preceding audio), transcripts and a stream of changed images from the current display to the selected service when triggered. MiniCPM-o uses an existing local gateway. This may incur charges. Check “只发送决策图” to disable background images. Audio and per-step images from the current display are still sent. A Mandarin Gemini Live command opened the browser on one Mac. See the [live test record](live-models.md) for limitations. See the [key storage, scheduling and acceptance record](streaming-0.7.md) and [previous record](native-streaming.md) (in Chinese).

Try “Open the browser and search for space news” or “Open example.com”. Supported ordinary actions need no confirmation. The model must operate the browser step by step to search. Typing and submission require focus checks. Only a single eligible file selected in Finder can be moved to Trash. Confirm on the Step Guard card, with Control + Option + Return or via the menu. The default 15-second timeout can be shortened to 3 seconds. Say “stop”, right-click the menu bar icon or press Control + Option + period to stop. See the previous [guide and acceptance record](computer-use.md) and [latency research](computer-use.md#延迟研究) (Chinese).

For native text input, try “Type Ocean 42 in the Project name field” on a blank form. The model chooses the target. Airstep checks the focused field before and after writing. Ordinary text fields cannot be submitted automatically. See [input requirements and test results](input-engine.md) (Chinese).

With Rust and the platform toolchain available, run this command at the project root. Append `-- --no-mic` to disable native voice input and Mac display capture. Mac voice input requires the .app bundle with permission descriptions.

```sh
cargo run --manifest-path desktop/Cargo.toml --locked --offline
```

Only macOS ARM64 has been built and exercised, with partial workflow coverage. The Windows and Linux adapters have yet to be compiled or run on their target systems. See the [migration plan, requirements, and verification record](rust-desktop.md) (in Chinese).

## Hands-free turns, text location, and model selection in the separate web app

Open “模型与服务” (Models and services) in the full panel. Built-in commands are the default. Options include local HTTP, an existing Codex CLI or Claude Code login, OpenAI, Anthropic, Gemini, DeepSeek, international Qwen, OpenRouter and a custom compatible HTTPS endpoint. CLI tools may go online. Claude Code accepts text only. Codex can receive images with separate consent. Cloud text and screenshot sharing require separate consent. Saving changes clears context and stops sharing. Settings last for this process only. Select the provider at launch for live input.

- Enable “连续对话” (Hands-free turns) with browser recognition for up to five turns after consent. An approval request, stopping, moving the page into the background or a recognition failure ends the loop.
- The page monitors visual changes during sharing. With Mac Vision enabled, enter “读屏” (Read screen) or “找到 搜索” (Find 搜索) to read or mark text. Marks are for guidance only. Say “a little more” within 45 seconds after scrolling to request another safety-checked step.
- The commands below select external services. Open-ended questions may incur charges. Review [data flow, model requirements and test results](live-assistant.md) (Chinese) first. Codex completed real inference on synthetic images and also experienced timeouts. Claude Code and other cloud providers have not been verified with live services.

```sh
python -m airstep --open --provider codex
python -m airstep --open --provider claude
python -m airstep --open --provider custom --model MODEL_ID
```

## Run from the project directory

You need Python 3.9+ and a desktop browser. Python 3.12 is recommended. Preview mode requires no additional dependencies, system permissions, or API keys.

```sh
python -m airstep demo
python -m airstep doctor
python -m airstep --open
```

On macOS and Linux, you can use `python3`. On Windows, you can use `py -3`. On the current development machine, you can run `.venv/bin/python -m airstep --open` directly. If you omit `--open`, open the temporary link printed in the terminal manually. The link contains a random token for the current process. Keep it private. Press Ctrl+C to stop the service.

1. Enter “现在几点了” (“What time is it?”), then try “向下滚动；press tab” (“Scroll down, then press Tab”). The panel shows the plan.
2. For voice input, first read the information on the right about where your data goes. Click the microphone, confirm, and say one sentence. The browser submits only the final transcript. An interim stop command can cancel the turn. When using local transcription, click a second time to end the recording. The maximum recording time is 20 seconds.
3. For visual input, click “选择共享窗口” (Choose a window to share). Select a test window that contains no private information. Airstep captures one frame when you ask a question, with the longer side capped at 1280 pixels. Without a vision model it reports dimensions and changes. The Mac desktop build can also read text. Click “停止共享” (Stop sharing) to end capture.
4. Click “停止” (Stop) on the page or press Esc to cancel the current turn, stop recording, and end screen sharing. With the page focused, press Esc twice within one second to lock the panel. Click “清空对话” (Clear conversation) to unlock it. Stopping cannot recall data or input events already sent.

**Permissions.** Voice input requires microphone access. Screen sharing requires permission from both the browser and the operating system. Optional live input may require Accessibility and Input Monitoring permissions. You can decline permissions and continue using text in preview mode. Airstep does not automatically install software, change permissions, or configure model credentials.

## Local commands

| Examples | Behavior and limits |
|---|---|
| 你好 (Hello), 现在几点了 (What time is it?), 停止 (Stop) | Airstep can respond or stop without a model. |
| 向下滚动 (Scroll down), 向上滚动 (Scroll up), `scroll -3` | Positive values scroll up and negative values scroll down. The magnitude ranges from 1 to 5. The actual distance varies by platform. |
| 下一页 (Page Down), 上一页 (Page Up), `press tab` | Allowed keys are tab, up, down, left, right, page_up, and page_down. |
| 点击 (Click), `click` | Click once at the current pointer position. |
| `click 120 60` | Preview only. Coordinates are relative to the top-left corner of the scaled image. A frame is required. |
| `type Hello`, `输入 你好` (Type “Hello” in Chinese) | Preview a single line of text only. The summary gives only the character count. |
| `scroll -2; press tab` | Separate up to six steps with semicolons. Preview only. One invalid step causes Airstep to reject the entire sequence. |

## Optional open-ended conversation, visual planning, and speech transcription

By default, Airstep uses rules and short replies. **Open-ended conversations require a connected model.** This section covers local HTTP. Replace the example ports and model names below with those of your existing services. These commands do not download or start models. You can use either service on its own or both together.

```sh
python -m airstep --open --model-port 8080 --model my-vision-model
python -m airstep --open --stt-port 8081 --stt-model whisper-1
```

- Chat uses `http://127.0.0.1:<端口>/v1/chat/completions`. Replace the placeholder 端口 with the port number. Open-ended questions include the last four turns of conversation with the model and, while sharing, the current JPEG frame. The service must return a JSON string in `choices[0].message.content`, for example `{"reply":"建议向下滚动。","steps":["scroll -3"]}` (“I suggest scrolling down”). Requests with frames require a model that accepts images. By default, Airstep only previews model suggestions.
- Speech transcription uses `/v1/audio/transcriptions` with the multipart fields `model` and `file`. The service should accept the WebM, MP4, or Ogg format recorded by your browser and return a response such as `{"text":"向下滚动"}` (“Scroll down”). If you omit the transcription port, Airstep uses browser speech recognition. Support varies by browser.
- The local HTTP adapters send no credentials and do not follow redirects. Connect only to local services you trust. Those services may store or forward data.
- **Browser speech features may use the network.** [SpeechRecognition](https://developer.mozilla.org/en-US/docs/Web/API/SpeechRecognition) may send audio to the browser vendor. For strictly offline use, use text or a verified offline transcription service.
- Airstep does not intentionally write conversations, recordings, or screenshots to disk. Click “清空对话” (Clear conversation) to clear both the visible history and the server's conversation context. The tab stores the token in sessionStorage. The service binds only to 127.0.0.1 and checks the Host, Origin, and token. Use a single tab because all tabs connected to the same process share state.

## Optional live input (experimental)

The project's macOS virtual environment on the development machine already contains pynput 1.8.2, installed with approval. In other environments, obtain permission to install dependencies first, then use `requirements-drive.txt` to prepare the project virtual environment. Run `python -m airstep --drive --open` with that environment's Python. Do not run with administrator privileges.

With `--drive` alone, only a directly requested single scroll, navigation keypress, or click at the current pointer position can prompt for live input. **Check the target, keyboard focus, and shortcut conflicts before confirming.** Airstep cannot tell whether the pointer is over a payment, send, or delete button.

1. Prepare the target in a test application that contains no sensitive information. Submit a command and click “确认这一步” (Confirm this step) within 30 seconds. Each confirmation covers one action.
2. Within the next 15 seconds, switch to the target and move the mouse, release all modifier keys, then press and release F8. The foreground application also receives F8. Cancel if that creates a conflict. Keep the mouse and keyboard idle for 0.8 seconds.
3. While Airstep is waiting, press Esc anywhere to cancel. After you press F8, any mouse activity or other keypress also cancels the pending action. Airstep takes no action if input monitoring is unavailable, if it does not detect both movement and confirmation, or if the wait times out. It releases keys and mouse buttons immediately after sending input. Even if the operating system accepts an input event, the target application may not have completed the task.

## Automatic execution of model plans and visual verification (experimental)

```sh
python -m airstep --open --tray --drive --auto --model-port 8080 --model my-vision-model
```

The model must accept two images in a single request and follow the [verification protocol](../airstep/providers.py) to return `{"pass":true,"evidence":"可见结果"}` (“visible result”). No credentials need to be configured. Replace the example model name and port with those of your service.

1. Share only one target window that contains no sensitive information. Ask for a task that requires model planning, such as “请浏览下一屏并找到目录” (“Please look through the next screen and find the table of contents”). Airstep only previews model plans if you are not sharing a window, if `--auto` is off, or if the plan includes actions such as clicking or typing. The model cannot approve its own plan.
2. Review the **entire plan** under “自动执行” (Automatic execution). A plan may contain up to six steps, limited to scrolling and navigation keys. Click “确认整份计划” (Confirm the entire plan) within 30 seconds. As described above, switch to the target window, move the mouse, release modifier keys, and press F8. One approval covers that specific plan. Leave the mouse and keyboard idle during execution. To stop at any time, press Esc, move the mouse, or use the tray menu.
3. Before sending each step, Airstep checks the foreground window and the shared image. It captures another frame after the action. If the image stays the same, the target changes, verification is inconclusive, or a timeout occurs, Airstep stops the remaining steps without retrying automatically. It cannot undo actions already sent. On the final step, the model must also confirm that the task goal has been met. The model can make mistakes, so check the final result yourself.
4. Direct commands also use before-and-after frame checks while sharing. Without a model, Airstep can only report whether the image changed. Direct commands run without visual verification when sharing is off.

**Limitations.** The browser's shared source cannot be reliably matched to the operating system's foreground window. You must confirm that they match. The foreground window ID and image similarity cannot establish that the focused control or a sensitive field is safe to use. Avoid using this feature for payments, passwords, sending messages, deleting items, or similar tasks. Wayland remains preview-only.

## System tray and local installer candidates

When running from source, add `--tray` to enable the tray menu. It lets you open the panel, stop a task, or quit. Running the tray from source requires Swift on macOS, Windows PowerShell and WinForms on Windows, or GTK 3, an indicator library, and a desktop indicator host on Linux. Some X11 desktops can use a legacy status icon. Desktop settings can also affect whether the icon appears. If the tray is unavailable, run the command without `--tray`.

Use the following instructions **only after obtaining permission to install**. The three installer candidates are in the local `dist/` directory and are excluded from Git commits. They contain the application code, web interface, and platform-specific tray and start in preview mode by default. All require an existing Python 3.9+ installation and a browser. They do not bundle Python, input driver dependencies, or models. The packages have not undergone release signing, notarization, or installation acceptance testing on the target systems. If your operating system blocks a package, run the source in preview mode. Do not bypass security checks.

| Installer candidate | Installation and launch | Notes |
|---|---|---|
| Airstep-0.2.0-macOS-universal.pkg | Once authorized, open the package in the system installer. When installation finishes, launch Airstep from Applications. | Requires macOS 14+. Includes ARM64 and Intel tray binaries. The launcher looks for python3 in /opt/homebrew/bin, /usr/local/bin, or /usr/bin if developer tools are already installed. |
| Airstep-0.2.0-Windows-x64-Setup.exe | Run the installer, check the destination, and enter y to confirm. Launch Airstep 0.2.0 from the Start menu. | Installs per user in a versioned Airstep directory under %LOCALAPPDATA%. Requires py -3 or python.exe. Installation stops if a directory with the same name already exists. There is no automatic uninstaller. |
| airstep_0.2.0_all.deb | On a Debian-based system with the dependencies in place, open the package in the system software installer once authorized. Then run `airstep --open` or launch it from the applications menu. | Requires system Python and GTK 3. Launching from the applications menu enables the tray by default. On other Linux distributions, run from source. |

Build locally with `python packaging/build.py`. To build just one target, specify `mac`, `windows`, or `linux`. Building all targets requires macOS developer tools, Swift, Go, and Python. The Windows cross-build disables the Go module proxy and toolchain downloads. Verify the packages with `python packaging/check.py` and `dist/SHA256SUMS`. The check script runs on macOS only. It unpacks the packages, runs the tray callback self-test, and checks the files without invoking the installers.

## Development and verification

```sh
python -m unittest discover -v
node --check airstep/web/app.js
node tests/browser.mjs
AIRSTEP_SIMULATION=1 node tests/browser.mjs
```

The Python tests use only the standard library. The JavaScript checks require Node 22+ to be installed, and the browser integration tests also require Chrome. Set the `CHROME` and `PYTHON` environment variables to specify executable paths. The second browser test also simulates planning, verification, and mouse and keyboard input. The example uses POSIX shell syntax. The browser tests use temporary directories and simulated media without accessing the actual screen or microphone.

See the [architecture and Freefall research](design.md) and the [platform verification records and next steps](validation.md) for details.
