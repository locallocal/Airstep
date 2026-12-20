#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

mod state;
mod vault;
mod profile;
mod outbox;
#[cfg(any(not(target_os="macos"), test))]
mod speech;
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
use std::process::{Child, Command, Stdio};
use std::sync::mpsc::{self, Receiver, TryRecvError};
use std::thread;
use std::time::{Duration, Instant};

struct App {
    child: Option<Child>,
    input: Option<std::sync::Arc<outbox::Outbox>>,
    replies: Receiver<String>,
    state: State,
    closing: bool,
    stop_acks: usize,
    #[cfg(any(not(target_os="macos"), test))]
    voice: speech::Voice,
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
            "--drive" | "--auto" | "--allow-images" => {}
            "--provider" | "--model" | "--stt-model" | "--port" | "--model-port" | "--stt-port" => {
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
        #[cfg(target_os="macos")]
        let python = if python == PathBuf::from("python3") {
            ["/opt/homebrew/bin/python3", "/usr/local/bin/python3", "/usr/bin/python3"]
                .iter().map(PathBuf::from).find(|p| p.is_file() &&
                    (!p.starts_with("/usr/bin") || std::path::Path::new("/Library/Developer/CommandLineTools").exists()
                    || std::path::Path::new("/Applications/Xcode.app").exists()))
                .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, "缺少 Python"))?
        } else { python };
        #[cfg(any(not(target_os="macos"), test))]
        let voice = speech::Voice::new(args, python.clone(), base.clone());
        let mut cmd = Command::new(python);
        #[cfg(all(target_os = "macos", not(test)))]
        cmd.env("AIRSTEP_VISION", env::current_exe()?);
        #[cfg(all(target_os="macos",test))]
        cmd.env("AIRSTEP_VISION","/usr/bin/false").env_remove("GEMINI_API_KEY");
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000); // CREATE_NO_WINDOW
        }
        #[cfg(not(target_os="macos"))]
        if !cfg!(test) && !env::args().any(|s|s=="--no-screen") {
            cmd.env("AIRSTEP_DESKTOP_CONTROL", "1");
        } else { cmd.env_remove("AIRSTEP_DESKTOP_CONTROL"); }
        let mut child = cmd.current_dir(base)
            .args(["-B", "-u", "-X", "utf8", "-m", "airstep", "--desktop-pipe"])
            .args(args).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn()?;
        let mut stdin = child.stdin.take().unwrap();
        let input = std::sync::Arc::new(outbox::Outbox::default());
        let commands = input.clone();
        thread::spawn(move || {
            while let Some(cmd)=commands.take() {
                if writeln!(stdin,"{cmd}").and_then(|_|stdin.flush()).is_err() { break; }
            }
            commands.close();
        });
        let output = child.stdout.take().unwrap();
        let (sender, replies) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(output).lines().map_while(Result::ok) {
                if line.len() > 20000 || sender.send(line).is_err() { break; }
                #[cfg(not(test))]
                native::wake();
            }
            drop(sender);
            #[cfg(not(test))]
            native::wake();
        });
        let mut state=State::new();
        if args.is_empty() && !cfg!(any(test,feature="native-test")) {
            state.prefs=profile::Preferences::desktop();
        }
        #[cfg(feature="native-test")]
        if let Some(dir)=env::var_os("AIRSTEP_TEST_PROFILE_DIR") {
            state.prefs=profile::Preferences::open(PathBuf::from(dir).join("fixture.conf"));
        }
        Ok(Self {
            #[cfg(any(not(target_os="macos"), test))]
            voice,
            child: Some(child), input: Some(input), replies, state, stop_acks: 0, closing: false })
    }

    fn write(&mut self, line: Option<String>) {
        if let (Some(cmd), Some(input)) = (line, self.input.as_mut()) {
            if cmd.starts_with("stop\t") { self.stop_acks += 1; }
            if !input.push(cmd) {
                if let Some(child)=self.child.as_mut() { let _ = child.kill(); }
                self.state.offline();
            }
        }
    }

    fn update(&mut self, event: Option<Event>) -> bool {
        let now = Instant::now();
        // Revoke the previous request before draining any late step.
        if matches!(event, Some(Event::Revise)) {
            let cmd=self.state.event(Event::Revise,now);
            self.write(cmd);
            return true;
        }
        if matches!(event, Some(Event::Media(_))) {
            let cmd = self.state.event(event.unwrap(),now);
            self.write(cmd);
            return self.state.phase==Phase::Offline;
        }
        let mut changed = event.is_some() || (self.state.standalone && self.state.phase == Phase::Starting);
        if self.state.standalone && self.state.phase == Phase::Starting { self.state.phase = Phase::Idle; }
        if self.state.phase != Phase::Offline && !self.state.standalone {
            loop {
                match self.replies.try_recv() {
                    Ok(line) => {
                        // A delayed ACK for our own stop must not tear down a new turn.
                        if self.stop_acks > 0 && line.starts_with("stopped\t") && line.ends_with('\t') {
                            self.stop_acks -= 1;
                            continue;
                        }
                        self.state.receive(&line, now);
                        if line.starts_with("ready\t") && env::args().any(|s|s=="--settings") {
                            #[cfg(any(not(target_os="macos"), test))]
                            self.voice.stop();
                            let command = self.state.event(Event::Full,now);
                            self.write(command);
                        }
                        #[cfg(any(not(target_os="macos"), test))]
                        if let Some((kind, value)) = &self.state.form {
                            if kind=="saved" || kind=="resumed" { self.voice.configure(value); }
                            if kind=="resumed" { self.voice.resume(); }
                        }
                        #[cfg(any(not(target_os="macos"), test))]
                        if line.starts_with("service\t") || line.starts_with("stopped\t") {
                            self.voice.stop();
                        }
                    }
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
        let config = self.state.poll_vault();
        changed |= self.state.form.is_some();
        self.write(config);
        if let Some(cmd) = self.state.expire(now) {
            changed = true;
            self.write(Some(cmd));
        }
        #[cfg(any(not(target_os="macos"), test))]
        let event = {
            if self.state.phase == Phase::Offline || matches!(event,
                Some(Event::Escape | Event::Stop | Event::Quit | Event::Full | Event::Collapse)) {
                self.voice.stop();
            }
            if event.is_none() {
                let prior = (self.state.phase, self.state.message.clone());
                let recognized = self.voice.poll(&mut self.state);
                changed |= recognized.is_some() || prior.0 != self.state.phase || prior.1 != self.state.message;
                recognized
            } else { event }
        };
        if let Some(event) = event {
            self.closing |= matches!(event, Event::Quit);
            let line = self.state.event(event, now);
            #[cfg(any(not(target_os="macos"), test))]
            if self.state.form.as_ref().is_some_and(|(kind,_)|kind=="listen") { self.voice.resume(); }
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
        if let Some(q)=&self.input {q.close();}
        let Some(child) = self.child.as_mut() else { return; };
        for _ in 0..60 {
            if let Ok(Some(_)) = child.try_wait() { return; }
            thread::sleep(Duration::from_millis(25));
        }
        let _ = child.kill();
        let _ = child.wait();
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
        app.update(event).then(|| {
            let mode = if app.state.standalone { format!("{} · 独立", app.state.mode) }
                       else if app.state.mode.contains("MiniCPM Realtime") { format!("{} · 本机网关", app.state.mode) }
                       else if app.state.external { format!("{} · 外部", app.state.mode) }
                       else { app.state.mode.to_owned() };
            #[cfg(not(target_os="macos"))]
            let mode = {
                let label = mode;
                if app.voice.enabled { format!("● 正在听 · {label}") } else { label }
            };
            (mode, app.state.message.clone(), app.state.phase, app.state.step.take(), app.state.form.take())
        })
    });
    if let Some((mode, message, phase, _step, form)) = next {
        native::render(&mode, &message, phase);
        if let Some((kind, value))=form { native::settings(&kind, &value); }
        #[cfg(target_os = "macos")]
        if let Some(step) = _step { native::perform(&step); }
    }
}

fn main() -> io::Result<()> {
    let args: Vec<_> = env::args().skip(1).filter(|s| s != "--show" && s != "--settings" && s != "--no-mic" && s != "--no-screen").collect();
    #[cfg(target_os = "macos")]
    if args == ["--live-peer-stdio"] {
        extern "C" { fn air_peer(source: *const std::os::raw::c_char) -> i32; }
        let source=std::ffi::CString::new(include_str!("live_peer.js")).unwrap();
        std::process::exit(unsafe { air_peer(source.as_ptr()) });
    }
    #[cfg(target_os = "macos")]
    if args.len()==1 && matches!(args[0].as_str(), "--realtime-stdio" | "--gemini-live-stdio" |
        "--gemini-duplex-stdio" | "--qwen-live-stdio" | "--doubao-live-stdio" | "--minicpm-live-stdio" | "--minicpm-video-stdio") {
        extern "C" { fn air_realtime(kind: *const std::os::raw::c_char) -> i32; }
        let kind = std::ffi::CString::new(args[0].as_str()).unwrap();
        std::process::exit(unsafe { air_realtime(kind.as_ptr()) });
    }
    #[cfg(target_os = "macos")]
    if args == ["--vision-stdin"] {
        extern "C" { fn air_vision() -> i32; }
        std::process::exit(unsafe { air_vision() });
    }
    if !validate(&args) {
        return Err(io::Error::new(io::ErrorKind::InvalidInput,
            "用法: airstep-desktop [--show] [--settings] [--no-mic] [--no-screen] [--drive] [--auto] [--provider SERVICE] [--model-port N] [--model NAME] [--allow-images] [--stt-port N --stt-model NAME] [--port N]"));
    }
    let app = match App::launch(&args) {
        Ok(app) => app,
        #[cfg(target_os = "macos")]
        Err(_) if args.is_empty() => {
            let mut state = State::new();
            state.standalone = true;
            state.mode = "缺少模型服务";
            state.phase = Phase::Starting;
            state.message = "Computer Use 需要 Python 3.9+ 和视觉模型。".into();
            App {
                #[cfg(test)]
                voice: speech::Voice::new(&[], PathBuf::new(), PathBuf::new()),
                child: None, input: None, replies: mpsc::channel().1, state, stop_acks: 0, closing: false }
        }
        Err(err) => return Err(err),
    };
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
    fn real_service_refuses_model_free_actions() {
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
        assert!(app.state.message.contains("视觉模型"));
        app.update(Some(Event::Quit));
        wait(&mut app, Phase::Offline);
    }
}

#[cfg(all(test,target_os="macos"))]
#[test]
fn restart_gemini_without_capture_or_key_echo() {
    use std::fs;
    use std::os::unix::fs::PermissionsExt;
    fn wait(app:&mut App, expected:&str) -> String {
        for _ in 0..300 {
            app.update(None);
            if let Some((kind,value))=app.state.form.take() {
                assert_eq!(kind,expected,"{}",app.state.message);
                return value;
            }
            thread::sleep(Duration::from_millis(10));
        }
        panic!("no {expected} reply");
    }
    let dir=env::temp_dir().join(format!("restart-{}",std::process::id()));
    fs::create_dir(&dir).unwrap();
    let path=dir.join("desktop.conf");
    let launch=|| {
        let mut app=App::launch(&[]).unwrap();
        app.state.prefs=profile::Preferences::open(path.clone());
        app
    };
    let fields="gemini-live|gemini-live-1||||1|1|1|0111101";
    let mut first=launch();
    while first.state.phase==Phase::Starting {
        first.update(None);
        thread::sleep(Duration::from_millis(10));
    }
    first.update(Some(Event::Configure(format!("0|{fields}"),"test-vault-only".into())));
    wait(&mut first,"saved");
    let saved=fs::read_to_string(&path).unwrap();
    assert_eq!(saved,format!("v1|{fields}|"));
    assert_eq!(fs::metadata(&path).unwrap().permissions().mode()&0o777,0o600);
    first.update(Some(Event::Configure("1|local|broken|65536|||1|1|0".into(),String::new())));
    wait(&mut first,"invalid");
    assert_eq!(fs::read_to_string(&path).unwrap(),saved);
    drop(first);

    let mut second=launch();
    assert_eq!(wait(&mut second,"available"),format!("0|{fields}"));
    assert!(!second.voice.enabled && !second.state.external && second.state.prefs.needs_restore);
    second.update(Some(Event::Full));
    assert_eq!(wait(&mut second,"settings"),format!("0|{fields}"));
    assert!(!second.state.external && second.state.prefs.pending.is_none());
    second.update(Some(Event::Resume));
    wait(&mut second,"resumed");
    assert!(second.state.mode.contains("Gemini Live") && !second.state.prefs.needs_restore);
    second.update(Some(Event::Configure("1|local|||||0|0|0".into(),String::new())));
    wait(&mut second,"saved");
    drop(second);
    let mut third=launch();
    assert!(wait(&mut third,"available").starts_with("0|local|||||0|0|0|"));
    assert!(!third.state.prefs.needs_restore && !third.state.external);
    drop(third);
    fs::remove_dir_all(dir).unwrap();
}
