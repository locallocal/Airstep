# Airstep

[简体中文](README.md) | English

Airstep is a desktop assistant prototype for Windows, macOS, and Linux. A Python process serves the control panel on your computer. You can ask questions by text or voice, listen to replies, and review proposed actions. Airstep defaults to preview mode. Version 0.2.0 includes an optional native system tray and three locally built installer candidates. Installation has yet to be verified on each platform.

## Rust desktop app (0.3.0-dev, experimental)

By default, Airstep shows a single menu bar or system tray icon. Click it to expand a compact native panel for text input, previews, single-step confirmation, and stopping tasks. Collapsing the panel cancels the current task. Select “语音与屏幕…” (Voice and screen) to open the full panel in a browser. Rust manages the desktop process and interaction state. The local service still requires Python 3.9+. The 0.2.0 installers do not include this version.

With Rust and the platform toolchain already available, run the following from the project root. Append `-- --show` to expand the panel on startup.

```sh
cargo run --manifest-path desktop/Cargo.toml --locked --offline
```

Only macOS ARM64 has been built and exercised, with partial workflow coverage. The Windows and Linux adapters have yet to be compiled or run on their target systems. See the [migration plan, requirements, and verification record](docs/rust-desktop.md) (in Chinese).

## Run from the project directory

You need Python 3.9+ and a desktop browser. Python 3.12 is recommended. Preview mode requires no additional dependencies, system permissions, or API keys.

```sh
python -m airstep demo
python -m airstep doctor
python -m airstep --open
```

On macOS and Linux, you can use `python3`. On Windows, you can use `py -3`. On the current development machine, you can run `.venv/bin/python -m airstep --open` directly. If you omit `--open`, open the temporary link printed in the terminal manually. The link contains a random token for the current process. Keep it private. Press Ctrl+C to stop the service.

1. Enter “现在几点了” (“What time is it?”), then try “向下滚动；press tab” (“Scroll down, then press Tab”). The panel shows the plan and reads the explanation aloud in Chinese. You can turn off spoken replies on the right.
2. For voice input, first read the information on the right about where your data goes. Click the microphone, confirm, and say one sentence. The browser submits only the final transcript. Turning the microphone back on interrupts spoken replies. When using local transcription, click a second time to end the recording. The maximum recording time is 20 seconds.
3. For visual input, click “选择共享窗口” (Choose a window to share). Select a test window that contains no private information. Airstep captures one frame when you ask a question, with the longer side capped at 1280 pixels. Without a connected model, it can only report the frame dimensions and whether the image has changed. Click “停止共享” (Stop sharing) to end capture.
4. Click “停止” (Stop) on the page or press Esc to cancel the current turn, stop recording and speech playback, and end screen sharing. With the page focused, press Esc twice within one second to lock the panel. Click “清空对话” (Clear conversation) to unlock it. Stopping cannot recall data or input events already sent.

**Permissions.** Voice input requires microphone access. Screen sharing requires permission from both the browser and the operating system. Optional live input may require Accessibility and Input Monitoring permissions. You can decline permissions and continue using text in preview mode. Airstep does not automatically install software, change permissions, or configure model credentials.

## Local commands

| Examples | Behavior and limits |
|---|---|
| 你好 (Hello), 现在几点了 (What time is it?), 停止 (Stop) | Airstep can respond or stop without a model. |
| 向下滚动 (Scroll down), 向上滚动 (Scroll up), `scroll -3` | Positive values scroll up and negative values scroll down. The magnitude ranges from 1 to 5. The actual distance varies by platform. |
| 下一页 (Page Down), 上一页 (Page Up), `press tab` | Allowed keys are tab, up, down, left, right, page_up, and page_down. |
| 点击 (Click), `click` | Click once at the current pointer position. |
| `click 120 60` | Preview only. Coordinates are relative to the top-left corner of the scaled image. A frame is required. |
| `type Hello`, `输入 你好` (Type “Hello” in Chinese) | Preview a single line of text only. The spoken explanation gives only the character count. |
| `scroll -2; press tab` | Separate up to six steps with semicolons. Preview only. One invalid step causes Airstep to reject the entire sequence. |

## Optional open-ended conversation, visual planning, and speech transcription

By default, Airstep uses rules and short replies. **Open-ended, multi-turn conversations require a local model service that is already running.** Replace the example ports and model names below with those of your existing services. These commands do not download or start models. You can use either service on its own or both together.

```sh
python -m airstep --open --model-port 8080 --model my-vision-model
python -m airstep --open --stt-port 8081 --stt-model whisper-1
```

- Chat uses `http://127.0.0.1:<端口>/v1/chat/completions`. Replace the placeholder 端口 with the port number. Open-ended questions include the last four turns of conversation with the model and, while sharing, the current JPEG frame. The service must return a JSON string in `choices[0].message.content`, for example `{"reply":"建议向下滚动。","steps":["scroll -3"]}` (“I suggest scrolling down”). Requests with frames require a model that accepts images. By default, Airstep only previews model suggestions.
- Speech transcription uses `/v1/audio/transcriptions` with the multipart fields `model` and `file`. The service should accept the WebM, MP4, or Ogg format recorded by your browser and return a response such as `{"text":"向下滚动"}` (“Scroll down”). If you omit the transcription port, Airstep uses browser speech recognition. Support varies by browser.
- The local HTTP adapters send no credentials and do not follow redirects. Connect only to local services you trust. Those services may store or forward data.
- **Browser speech features may use the network.** [SpeechRecognition](https://developer.mozilla.org/en-US/docs/Web/API/SpeechRecognition) may send audio to the browser vendor. [SpeechSynthesis](https://developer.mozilla.org/en-US/docs/Web/API/SpeechSynthesis) prefers a matching local voice and falls back to the browser default. For strictly offline use, turn off spoken replies and use text or a local transcription service you have verified works offline.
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

The model must accept two images in a single request and follow the [verification protocol](airstep/providers.py) to return `{"pass":true,"evidence":"可见结果"}` (“visible result”). No credentials need to be configured. Replace the example model name and port with those of your service.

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

The Python tests use only the standard library. The JavaScript checks require Node 22+ to be installed, and the browser integration tests also require Chrome. Set the `CHROME` and `PYTHON` environment variables to specify executable paths. The second browser test also simulates planning, verification, and mouse and keyboard input. The example uses POSIX shell syntax. The browser tests use temporary directories and simulated media without accessing the actual screen or microphone. Set `CHECK_LOCAL_VOICE=1` to also run a muted check of an existing local Chinese text-to-speech voice. Check its separately reported status. Passing the simulated tests does not establish that the voice check succeeded.

See the [architecture and Freefall research](docs/design.md) and the [platform verification records and next steps](docs/validation.md) for details.
