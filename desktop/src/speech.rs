// Win32/GTK continuous local voice turns. Poll from the UI timer, never block it on
// microphone or HTTP. Each job owns its own result channel.
use std::io::{self, Read, Write};
use std::path::PathBuf;
use std::process::{Command, Stdio, Child};
use std::sync::mpsc::{self, Receiver};
use std::thread;
use std::time::{Instant, Duration};
use crate::state::{Phase, State, Event};

const LISTEN: &str = r#"
$ErrorActionPreference='Stop'
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
Add-Type -AssemblyName System.Speech
$r = New-Object System.Speech.Recognition.SpeechRecognitionEngine
try {
    $r.LoadGrammar((New-Object System.Speech.Recognition.DictationGrammar))
    $r.SetInputToDefaultAudioDevice()
    $result = $r.Recognize([TimeSpan]::FromSeconds(8))
    if ($null -ne $result -and $result.Confidence -ge 0.60) { [Console]::Write($result.Text) }
} finally { $r.Dispose() }
"#;

fn windows_speech(script: &str) -> Command {
    let system = std::env::var_os("SystemRoot").unwrap_or_else(|| "C:\\Windows".into());
    let mut cmd = Command::new(PathBuf::from(system).join("System32/WindowsPowerShell/v1.0/powershell.exe"));
    cmd.args(["-NoLogo", "-NoProfile", "-NonInteractive", "-Command", script]);
    cmd
}

#[derive(Clone, Copy, PartialEq)]
enum Kind { Record, Recognize }

struct Job {
    child: Child,
    kind: Kind,
    deadline: Instant,
    output: Receiver<Vec<u8>>,
}

impl Drop for Job {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

impl Job {
    fn start(mut cmd: Command, input: Vec<u8>, kind: Kind, seconds: u64) -> io::Result<Self> {
        #[cfg(windows)] {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000);
        }
        let mut child = cmd.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn()?;
        let mut writer = child.stdin.take().unwrap();
        let reader = child.stdout.take().unwrap();
        let (send, output) = mpsc::channel();
        thread::spawn(move || {
            if writer.write_all(&input).is_err() { return; }
            drop(writer);
            let mut data = Vec::new();
            if reader.take(192001).read_to_end(&mut data).is_ok() && data.len() <= 192000 {
                let _ = send.send(data);
            }
        });
        Ok(Self { child, kind, deadline: Instant::now() + Duration::from_secs(seconds), output })
    }
}

pub struct Voice {
    job: Option<Job>,
    service: Option<(String, String)>,
    python: PathBuf,
    root: PathBuf,
    pub enabled: bool,
    available: bool,
    stop_only: bool,
    next: Instant,
}

impl Voice {
    pub fn new(args: &[String], python: PathBuf, root: PathBuf) -> Self {
        let value = |key| args.windows(2).find(|p| p[0] == key).map(|p| p[1].clone());
        let service = value("--stt-port").map(|p| (p, value("--stt-model").unwrap_or_else(|| "whisper-1".into())));
        let enabled = !cfg!(test) && !std::env::args().any(|s| s=="--no-mic") && (cfg!(windows) || service.is_some());
        Self { job: None, service, python, root, enabled, available: enabled, stop_only:false, next: Instant::now() }
    }

    pub fn configure(&mut self, pair: &str) {
        self.stop();
        self.service=pair.split_once('|').filter(|(p,n)| !p.is_empty() && !n.is_empty())
            .map(|(p,n)|(p.into(),n.into()));
        self.available = !cfg!(test) && !std::env::args().any(|s|s=="--no-mic") &&
            (cfg!(windows) || self.service.is_some());
    }

    pub fn resume(&mut self) { self.enabled = self.available; }

    pub fn stop(&mut self) { self.job = None; self.enabled = false; }

    fn start(&mut self, state: &mut State) {
            let job = if cfg!(windows) {
                Job::start(windows_speech(LISTEN), vec![], Kind::Recognize, 20)
            } else {
                let mut cmd = Command::new("/usr/bin/arecord");
                cmd.args(["-q","-t","raw","-d","6","-f","S16_LE","-c","1","-r","16000"]);
                Job::start(cmd, vec![], Kind::Record, 9)
            };
            if let Ok(job) = job {
                self.job = Some(job);
            } else { self.failed(state); }
    }

    fn failed(&mut self, state: &mut State) {
        self.stop();
        state.message = "语音未完成。请检查设备、系统语音组件及转写服务。".into();
    }

    pub fn poll(&mut self, state: &mut State) -> Option<Event> {
        if !matches!(state.phase,Phase::Idle|Phase::Asking) {
            self.job = None;
            return None;
        }
        if self.job.is_none() && self.enabled && Instant::now() >= self.next {
            self.stop_only = state.phase!=Phase::Idle;
            self.start(state);
        }
        let job = self.job.as_mut()?;
        let result = match job.child.try_wait() {
            Ok(None) if Instant::now() < job.deadline => return None,
            Ok(Some(status)) if status.success() => match job.output.try_recv() {
                Ok(bytes) => Some(bytes),
                Err(mpsc::TryRecvError::Empty) if Instant::now() < job.deadline => return None,
                _ => None,
            },
            _ => None,
        };
        let kind = job.kind;
        self.job = None;
        self.next = Instant::now() + Duration::from_millis(200);
        if let Some(bytes) = result {
            if kind == Kind::Record && bytes.len() == 192000 {
                if let Some((port, name)) = &self.service {
                    let mut cmd = Command::new(&self.python);
                    cmd.current_dir(&self.root).args(["-B","-X","utf8","-c",
                        include_str!("alsa_transcribe.py"),port,name]);
                    if let Ok(job) = Job::start(cmd, bytes, Kind::Recognize, 32) {
                        self.job = Some(job);
                        return None;
                    }
                }
            } else if kind == Kind::Recognize {
                if let Ok(text) = String::from_utf8(bytes) {
                    if crate::state::stop_phrase(&text) { self.stop(); return Some(Event::Stop); }
                    if self.stop_only || state.phase!=Phase::Idle { return None; }
                    if text.trim().is_empty() || text.chars().any(char::is_control) { return None; }
                    if state.external && !text.starts_with("助手") && !text.to_ascii_lowercase().starts_with("airstep ") {
                        state.message="外部模型请用“助手”开头。".into();
                        return None;
                    }
                    return Some(Event::Ask(text));
                }
            }
        }
        self.failed(state);
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn disabled_voice_never_opens_device() {
        let mut state = State::new();
        state.phase = Phase::Idle;
        let mut voice = Voice::new(&["--stt-port".into(), "8000".into()], PathBuf::new(), PathBuf::new());
        assert!(!voice.enabled);
        assert!(voice.poll(&mut state).is_none());
        assert!(voice.job.is_none());
    }

    #[test]
    #[cfg(unix)]
    fn synthetic_transcript_and_interruption() {
        let mut voice = Voice::new(&[], PathBuf::new(), PathBuf::new());
        let mut state = State::new();
        state.phase = Phase::Idle;
        voice.job = Some(Job::start(Command::new("/bin/cat"), "下一页".as_bytes().to_vec(),
                                    Kind::Recognize, 3).unwrap());
        let mut received = false;
        for _ in 0..100 {
            if let Some(Event::Ask(line)) = voice.poll(&mut state) {
                assert_eq!(line, "下一页");
                received = true;
                break;
            }
            thread::sleep(Duration::from_millis(10));
        }
        assert!(received);

        state.phase = Phase::Idle;
        voice.job = Some(Job::start(Command::new("/bin/cat"), b"click".to_vec(),
                                    Kind::Recognize, 3).unwrap());
        voice.stop();
        assert!(voice.poll(&mut state).is_none());
    }
}
