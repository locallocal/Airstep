#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

mod state;
#[cfg(target_os = "macos")]
#[path = "macos.rs"]
mod native;
#[cfg(target_os = "windows")]
#[path = "windows.rs"]
mod native;
#[cfg(target_os = "linux")]
#[path = "linux.rs"]
mod native;

use state::{Event, Phase, State};
use std::cell::RefCell;
use std::env;
use std::io::{self, BufRead, BufReader, Write};
use std::path::PathBuf;
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::mpsc::{self, Receiver, TryRecvError};
use std::thread;
use std::time::{Duration, Instant};

struct App {
    child: Child,
    input: ChildStdin,
    replies: Receiver<String>,
    state: State,
    closing: bool,
}

fn root() -> io::Result<PathBuf> {
    // Source builds always use the checkout, never a package in the caller's cwd.
    let exe = env::current_exe()?;
    let dir = exe.parent().ok_or(io::ErrorKind::NotFound)?;
    let package = if cfg!(target_os = "macos") && dir.ends_with("Contents/MacOS") {
        dir.join("../Resources")
    } else {
        dir.to_owned()
    };
    if package.join("airstep/desktop_pipe.py").is_file() {
        return package.canonicalize();
    }
    let checkout = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("..");
    if !dir.ends_with("Contents/MacOS") && checkout.join("airstep/desktop_pipe.py").is_file() {
        return checkout.canonicalize();
    }
    Err(io::Error::new(io::ErrorKind::NotFound, "未找到 Airstep 服务"))
}

fn validate(args: &[String]) -> bool {
    let mut iter = args.iter();
    while let Some(flag) = iter.next() {
        match flag.as_str() {
            "--drive" | "--auto" => {}
            "--model" | "--stt-model" | "--port" | "--model-port" | "--stt-port" => {
                if !iter.next().is_some_and(|s| !s.is_empty() && !s.starts_with('-')) {
                    return false;
                }
            }
            _ => return false,
        }
    }
    true
}

impl App {
    fn launch(args: &[String]) -> io::Result<Self> {
        let base = root()?;
        let venv = base.join(if cfg!(windows) { ".venv/Scripts/python.exe" } else { ".venv/bin/python" });
        let python = env::var_os("AIRSTEP_PYTHON").map(PathBuf::from)
            .unwrap_or_else(|| if venv.is_file() { venv } else if cfg!(windows) {
                "python.exe".into()
            } else { "python3".into() });
        let mut cmd = Command::new(python);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000); // CREATE_NO_WINDOW
        }
        let mut child = cmd.current_dir(base)
            .args(["-B", "-u", "-X", "utf8", "-m", "airstep", "--desktop-pipe"])
            .args(args).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn()?;
        let input = child.stdin.take().unwrap();
        let output = child.stdout.take().unwrap();
        let (sender, replies) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(output).lines().map_while(Result::ok) {
                if line.len() > 20000 || sender.send(line).is_err() { break; }
            }
        });
        Ok(Self { child, input, replies, state: State::new(), closing: false })
    }

    fn write(&mut self, line: Option<String>) {
        if let Some(cmd) = line {
            if writeln!(self.input, "{cmd}").and_then(|_| self.input.flush()).is_err() {
                self.state.offline();
            }
        }
    }

    fn update(&mut self, event: Option<Event>) -> bool {
        let now = Instant::now();
        let mut changed = event.is_some();
        if self.state.phase != Phase::Offline {
            loop {
                match self.replies.try_recv() {
                    Ok(line) => self.state.receive(&line, now),
                    Err(TryRecvError::Disconnected) => {
                        self.state.offline();
                        changed = true;
                        break;
                    }
                    Err(TryRecvError::Empty) => break,
                }
                changed = true;
            }
        }
        if let Some(cmd) = self.state.expire(now) {
            changed = true;
            self.write(Some(cmd));
        }
        if let Some(event) = event {
            self.closing |= matches!(event, Event::Quit);
            let line = self.state.event(event, now);
            self.write(line);
        }
        changed
    }
}

impl Drop for App {
    fn drop(&mut self) {
        if !self.closing {
            self.update(Some(Event::Quit));
        }
        for _ in 0..60 {
            if let Ok(Some(_)) = self.child.try_wait() { return; }
            thread::sleep(Duration::from_millis(25));
        }
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

thread_local! {
    static APP: RefCell<Option<App>> = const { RefCell::new(None) };
}

// All native callbacks arrive on the UI thread. Release the state borrow before
// rendering, since native widget updates may themselves deliver events.
fn dispatch(event: Option<Event>) {
    let next = APP.with(|slot| {
        let mut guard = slot.borrow_mut();
        let app = guard.as_mut()?;
        app.update(event).then(|| (app.state.mode, app.state.message.clone(), app.state.phase))
    });
    if let Some((mode, message, phase)) = next {
        native::render(mode, &message, phase);
    }
}

fn main() -> io::Result<()> {
    let args: Vec<_> = env::args().skip(1).filter(|s| s != "--show").collect();
    if !validate(&args) {
        return Err(io::Error::new(io::ErrorKind::InvalidInput,
            "用法: airstep-desktop [--show] [--drive] [--auto] [--model-port N --model NAME] [--stt-port N --stt-model NAME] [--port N]"));
    }
    let app = App::launch(&args)?;
    APP.with(|slot| *slot.borrow_mut() = Some(app));
    let result = native::run();
    APP.with(|slot| drop(slot.take()));
    result
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn no_extra_cli_modes() {
        assert!(!validate(&["--open".into()]));
        assert!(!validate(&["--model".into(), "--drive".into()]));
        assert!(validate(&["--model".into(), "local".into()]));
    }

    #[test]
    fn real_service_preview_and_shutdown() {
        let mut app = App::launch(&[]).unwrap();
        fn wait(app: &mut App, expected: Phase) {
            for _ in 0..150 {
                app.update(None);
                if app.state.phase == expected { return; }
                thread::sleep(Duration::from_millis(20));
            }
            panic!("timeout: {:?}", app.state.phase);
        }
        wait(&mut app, Phase::Idle);
        app.update(Some(Event::Ask("向下滚动".into())));
        wait(&mut app, Phase::Idle);
        assert!(app.state.message.contains("scroll -3"));
        app.update(Some(Event::Ask("删除文件".into())));
        wait(&mut app, Phase::Idle);
        assert!(app.state.message.contains("已拦截"));
        app.update(Some(Event::Quit));
        wait(&mut app, Phase::Offline);
    }
}
