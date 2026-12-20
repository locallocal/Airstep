<p align="center">
  <img src="desktop/assets/Airstep.png" width="112" height="112" alt="Airstep logo">
</p>
<h1 align="center">Airstep</h1>
<p align="center">Control your desktop by voice.</p>
<p align="center">
  English · <a href="README.zh-CN.md">简体中文</a> · <a href="docs/guide.md">User guide</a> · <a href="docs/streaming-0.7.md">Test results (中文)</a>
</p>

> “Open the browser and search for space news.”

Airstep uses a vision model to choose one action at a time and check the result on screen. On Mac, a small animated face follows your pointer and the floating Airbar shows the current request. Mouse activity alone does not cancel a task. Press Esc to stop.

**v0.7.0 · Experimental.** Only Apple silicon Macs have had partial desktop testing. Windows and Linux adapters are unverified on their target systems. Voice control and live model connections still need end-to-end testing.

For supported fields, platform limits and test evidence, see [desktop text input](docs/input-engine.md) (Chinese).

## Get started on macOS

You’ll need macOS 14+, Python 3.9+, Rust 1.74+, Apple command line tools and a vision model. From the repository root, build the app and open settings with listening paused.

```sh
cargo build --manifest-path desktop/Cargo.toml --release --locked --offline
python3 desktop/package.py desktop/target/release/airstep-desktop
open build/desktop/Airstep.app --args --settings
```

1. Choose a local vision service, a signed-in Codex CLI, or a cloud provider. Cloud API keys can be saved in Keychain. Leave the field blank to reuse a saved key.
2. Select **English (US)** for dictation, review the sharing options and click **应用并启动监听** (Apply and listen).
3. Review the system permission prompts, then try the example above. Airstep remembers your last applied settings and starts paused. Choose **恢复监听** (Resume listening) in the menu bar to use them again.

**Stop** by saying “stop”, clicking the red Airbar key, right-clicking the menu bar icon, or pressing **Control + Option + .** To quit, choose **退出 Airstep** from the menu bar icon.

## Before you speak

- **Screen sharing** on Mac uses the entire display under the pointer, including other visible windows. Switching Spaces changes the view. Once listening is enabled, triggered tasks can send the transcript and full-display images to the chosen model. Speak directly once listening starts. Nearby speech can also be shared, trigger actions and incur charges. On Mac you can select a wake word or push-to-talk in settings. Keep sensitive content off screen.
- **[Live models](docs/live-models.md)** on Mac include Gemini Live and Duplex, Qwen Omni, Doubao Seed, local MiniCPM-o, OpenAI Realtime and GPT-Live 1.2. GPT-Live uses a separately billed GPT-5.4 mini call for each desktop decision. With separate consent they receive microphone audio, including up to 0.6 seconds before activation. Airstep stays silent. Codex receives transcripts and images only.
- **Ordinary actions run without confirmation.** Moving one eligible Finder file to Trash requires manual confirmation within 15 seconds by default. Stopping cannot undo an action already sent.

For typed commands and a preview without desktop control, run `python3 -m airstep --open`. See the [user guide](docs/guide.md) for the separate web app, platform setup and tests.
