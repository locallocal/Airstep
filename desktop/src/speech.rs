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

// arecord emits mono S16_LE at 16 kHz. Keep six seconds as a hard cap
// for quiet speakers or noisy rooms, rather than a mandatory wait.
const CHUNK: usize = 320 * 2; // 20 ms
const LIMIT: usize = 300 * CHUNK;
fn read_pcm(mut input: impl Read) -> io::Result<Vec<u8>> {
    let mut audio = Vec::with_capacity(LIMIT);
    let mut block = [0u8;CHUNK];
    let (mut sound, mut quiet) = (0,0);
    while audio.len() < LIMIT {
        input.read_exact(&mut block)?;
        audio.extend_from_slice(&block);
        let energy = block.chunks_exact(2).map(|b| {
            let sample = i64::from(i16::from_le_bytes([b[0],b[1]]));
            sample*sample
        }).sum::<i64>() / 320;
        if energy >= 300*300 { sound += 1; }
        if energy < 100*100 {
            quiet += 1;
            if quiet >= 30 && sound >= 8 { break; }
            if quiet >= 30 { sound = 0; }
        } else {
            quiet = 0;
        }
    }
    Ok(audio)
}

struct Job {
    child: Child,
    kind: Kind,
    deadline: Instant,
    output: Receiver<Vec<u8>>,
    received: Option<Vec<u8>>,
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
            let data = if kind==Kind::Record {
                let Ok(data) = read_pcm(reader) else { return };
                data
            } else {
                let mut data=Vec::new();
                if reader.take(192001).read_to_end(&mut data).is_err() || data.len()>192000 { return; }
                data
            };
            if send.send(data).is_ok() {
                #[cfg(not(test))]
                crate::native::wake();
            }
        });
        Ok(Self { child, kind, deadline: Instant::now() + Duration::from_secs(seconds), output, received:None })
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
        if Instant::now()>=job.deadline { self.failed(state); return None; }
        if job.received.is_none() {
            match job.output.try_recv() {
                Ok(bytes) => job.received=Some(bytes),
                Err(mpsc::TryRecvError::Empty) => return None,
                Err(_) => { self.failed(state); return None; }
            }
        }
        // Only our own endpoint detector can return a short recording. Drop
        // reaps arecord before transcription, even if its pipe is still live.
        let early=job.kind==Kind::Record && job.received.as_ref().is_some_and(|b|b.len()<LIMIT);
        if !early {
            match job.child.try_wait() {
                Ok(None) => return None,
                Ok(Some(status)) if status.success() => (),
                _ => { self.failed(state); return None; }
            }
        }
        let result=job.received.take();
        let kind = job.kind;
        self.job = None;
        self.next = Instant::now() + Duration::from_millis(200);
        if let Some(bytes) = result {
            if kind == Kind::Record {
                if bytes.iter().all(|&b|b==0) { return None; }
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
    fn linux_pcm_endpoints_are_bounded_and_keep_pauses() {
        let blocks=|level:i16, n:usize| level.to_le_bytes().repeat(n*320);
        let spoken=[blocks(1200,15),blocks(0,25),blocks(900,10),blocks(10,100)].concat();
        assert_eq!(read_pcm(spoken.as_slice()).unwrap(),spoken[..80*CHUNK]);
        for level in [0,150,i16::MIN] {
            assert_eq!(read_pcm(blocks(level,300).as_slice()).unwrap().len(), LIMIT);
        }
        let click=[blocks(900,2),blocks(0,298)].concat();
        assert_eq!(read_pcm(click.as_slice()).unwrap().len(),LIMIT);
        assert!(read_pcm(&spoken[..55*CHUNK]).is_err());
    }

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
