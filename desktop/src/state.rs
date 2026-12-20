// The native client never interprets a task. Only stop/lock and transport
// transitions are local. A single outstanding observation owns each reply.
use crate::{profile::{Preferences, Profile}, vault};
use std::sync::mpsc::{Receiver, TryRecvError};
use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Phase { Starting, Idle, Asking, Running, Locked, Offline }

pub enum Event {
    #[allow(dead_code)]
    Resume,
    Ask(String), Configure(String, String), Media(String), Revise, Full, Abort, Stop, Collapse, Escape, Unlock, Quit,
}

pub struct State {
    pub phase: Phase,
    pub message: String,
    pub mode: &'static str,
    pub external: bool,
    pub standalone: bool,
    profile: u64,
    pub prefs: Preferences,
    save_failed: bool,
    pub form: Option<(String, String)>,
    pub step: Option<String>,
    pending: Option<vault::Request>,
    reading: Option<Receiver<vault::Result<String>>>,
    id: u64,
    deadline: Option<Instant>,
    escape: Option<Instant>,
}

pub fn stop_phrase(text: &str) -> bool {
    matches!(text.trim().trim_end_matches(['。','！','!','.','？','?']).trim().to_ascii_lowercase().as_str(),
        "停止"|"停"|"停下"|"取消"|"暂停"|"stop"|"cancel"|"pause")
}

impl State {
    pub fn new() -> Self {
        Self { phase: Phase::Starting, message:"正在连接本机助手…".into(),
            standalone:false, prefs:Preferences::default(), save_failed:false, pending:None, reading:None, form:None, profile:0, step:None, mode:"启动中", external:false, id:0, deadline:None, escape:None }
    }

    fn reset(&mut self) {
        self.pending=None;
        self.reading=None;
        self.step = None;
        self.deadline = None;
        if self.phase != Phase::Locked { self.phase = Phase::Idle; }
    }

    pub fn offline(&mut self) {
        self.reset();
        self.prefs.cancel();
        self.form=None;
        self.phase = Phase::Offline;
        self.message = "本机服务已断开。请退出并重新启动。".into();
    }

    fn startup(&mut self) {
        if let Some(saved)=&self.prefs.saved {
            self.form=Some(("available".into(),saved.display(self.profile)));
        }
        self.message=if self.prefs.unreadable { "配置无法读取 · 请重新核对设置".into() }
            else if self.prefs.needs_restore { "已记住配置 · 请手动恢复监听".into() }
            else { format!("{} · 已暂停监听",self.message) };
    }

    pub fn receive(&mut self, line:&str, _now:Instant) {
        let mut parts = line.splitn(3,'\t');
        let kind = parts.next();
        if parts.next().and_then(|s| s.parse::<u64>().ok()) != Some(self.id) || self.phase==Phase::Offline { return; }
        let text = parts.next().unwrap_or("");
        match kind {
            Some("ready") if self.phase==Phase::Starting && !text.contains(':') => {
                self.reset();
                self.mode = "未连接视觉模型";
                self.message = "请在“模型与服务”连接支持图片的模型。".into();
                self.startup();
            }
            Some("service" | "ready") => {
                let Some((version,text))=text.split_once(':') else { return self.offline(); };
                let Ok(version)=version.parse::<u64>() else { return self.offline(); };
                self.profile=version;
                let provider = text.trim_end_matches("+vision");
                self.external = provider!="local";
                self.mode = match text {
                    "openai-live+vision" => "Computer Use · GPT-Live 1.2",
                    "realtime+vision" => "Computer Use · Realtime",
                    "gemini-live+vision" => "Computer Use · Gemini Live",
                    "gemini-duplex+vision" => "Computer Use · Gemini Live Duplex",
                    "qwen-live+vision" => "Computer Use · Qwen Realtime",
                    "doubao-live+vision" => "Computer Use · Doubao Realtime",
                    "minicpm-video+vision" => "Computer Use · MiniCPM Realtime Video",
                    "minicpm-live+vision" => "Computer Use · MiniCPM Realtime",
                    _ if text.ends_with("+vision") => "Computer Use",
                    _ => "未连接视觉模型",
                };
                self.reset();
                self.message = format!("服务设置 · {provider} · {}", self.mode);
                if kind==Some("ready") { self.startup(); }
            }
            Some("prepared") if self.phase==Phase::Idle => {
                let Some(req)=self.pending.take() else {return};
                let Some((form,scope))=text.rsplit_once('|') else {return self.offline()};
                if form!=req.form {return self.offline();}
                let Some(profile)=self.prefs.pending.as_mut() else {return};
                let same_scoped_service=self.prefs.saved.as_ref().is_some_and(|saved|
                    !saved.scope.is_empty() && saved.fields.split('|').next()==profile.fields.split('|').next()
                    && saved.scope!=scope);
                if same_scoped_service || (self.prefs.restoring && profile.scope!=scope) {
                    // Do not re-use prefilled grants for a different destination, even on Apply.
                    self.prefs.saved=None;
                    self.prefs.needs_restore=false;
                    self.save_failed=true;
                    self.invalid("服务地址或工作空间已变化，请重新确认共享。");
                    return;
                }
                profile.scope=scope.into();
                match req.start(scope) {
                    Ok(rx)=>self.reading=Some(rx),
                    Err(e)=>self.invalid(e),
                }
            }
            Some("settings") if self.phase==Phase::Idle => {
                let value=self.prefs.saved.as_ref().map(|p|p.display(self.profile))
                    .unwrap_or_else(||text.to_owned());
                self.form=Some(("settings".into(),value));
                self.message="设置中 · 已暂停监听".into();
            }
            Some("invalid") if self.phase==Phase::Idle => self.invalid(text),
            Some("saved") if self.phase==Phase::Idle && self.prefs.pending.is_some() => {
                match self.prefs.accept() {
                    Ok(resumed)=>{
                        self.save_failed=false;
                        self.form=Some((if resumed {"resumed"} else {"saved"}.into(),text.into()));
                        self.message=if resumed {"已恢复服务配置"} else {"服务设置已保存 · 请恢复监听"}.into();
                    }
                    Err(_)=>{
                        self.save_failed=true;
                        self.invalid("未能写入本机配置，已暂停。请检查磁盘空间与配置目录后重新应用。");
                    }
                }
            }
            Some("stopped") => {
                self.cancel_settings();
                self.reset();
                self.message = "已停止。".into();
            }
            Some("result") if self.phase==Phase::Asking => {
                self.reset();
                self.message = text.to_owned();
            }
            #[cfg(target_os="macos")]
            Some("step") if self.phase==Phase::Asking && !text.is_empty() && !text.chars().any(char::is_control) => {
                self.phase = Phase::Running;
                self.message = "正在核对目标…".into();
                self.step = Some(text.to_owned());
            }
            _ => {}
        }
    }

    fn cancel_settings(&mut self) {
        self.prefs.cancel();
        self.pending=None;
        self.reading=None;
        self.form=None;
    }

    fn invalid(&mut self, reason:&str) {
        self.cancel_settings();
        self.form=Some(("invalid".into(),reason.into()));
        self.message=reason.into();
    }

    pub fn poll_vault(&mut self) -> Option<String> {
        let result=self.reading.as_ref()?.try_recv();
        if matches!(result,Err(TryRecvError::Empty)) {return None;}
        self.reading=None;
        match result {
            Ok(Ok(line)) if self.phase==Phase::Idle => return Some(line),
            Ok(Err(reason)) => self.invalid(reason),
            _ => self.invalid(vault::DENIED),
        }
        None
    }

    pub fn expire(&mut self, now:Instant) -> Option<String> {
        if self.deadline.is_some_and(|t|now>=t) {
            let stop = self.event(Event::Stop,now);
            self.message = "已停止 · 任务超时".into();
            return stop;
        }
        None
    }

    pub fn event(&mut self,event:Event,now:Instant) -> Option<String> {
        use Event::*;
        use Phase::*;
        if matches!(event,Stop|Abort|Collapse|Escape|Quit) ||
            (matches!(event,Full) && self.prefs.pending.is_some()) {
            self.cancel_settings();
        }
        if matches!(event,Quit) { return Some("quit".into()); }
        if matches!(self.phase,Starting|Offline) { return None; }
        match event {
            Escape => {
                if self.escape.is_some_and(|t|now.duration_since(t)<=Duration::from_secs(1)) {
                    self.phase=Locked;
                    self.message="已锁定。".into();
                }
                self.escape=Some(now);
                self.event(Stop,now)
            }
            Abort => {
                self.reset();
                self.message="任务结束".into();
                Some(format!("stop\t{}",self.id))
            }
            Stop | Collapse => {
                self.reset();
                if self.phase!=Locked { self.message="已停止。".into(); }
                Some(format!("stop\t{}",self.id))
            }
            Unlock if self.phase==Locked => {
                self.phase=Idle;
                self.message="已解锁。".into();
                self.escape=None;
                None
            }
            Revise if matches!(self.phase,Idle|Asking|Running) && !self.standalone => {
                self.step=None;
                self.phase=Running;
                self.deadline.get_or_insert(now+Duration::from_secs(90));
                self.id+=1;
                self.message="正在更新指令…".into();
                Some(format!("revise\t{}",self.id))
            }
            Ask(text) if matches!(self.phase,Idle|Running) && !self.save_failed && !self.prefs.needs_restore => {
                if stop_phrase(&text) { return self.event(Stop,now); }
                if !self.mode.starts_with("Computer Use") || self.standalone {
                    self.message="需要视觉模型 · 请检查 Python 和模型与服务设置。".into();
                    return None;
                }
                if text.trim().is_empty() || text.len()>2_080_000 || text.chars().any(char::is_control) {
                    return self.event(Stop,now);
                }
                self.deadline.get_or_insert(now+Duration::from_secs(90));
                self.phase=Asking;
                self.step=None;
                self.message="正在看屏幕…".into();
                self.id+=1;
                let kind=if cfg!(target_os="macos") { "observe" } else { "computer" };
                Some(format!("{kind}\t{}\t{}:{text}",self.id,self.profile))
            }
            Full if self.phase==Idle && self.standalone => {
                self.message="模型服务需要可用的 Python 3.9+。".into();
                None
            }
            Full if self.phase==Idle => Some("settings".into()),
            Resume if self.phase==Idle && self.prefs.pending.is_none() => {
                if self.save_failed || self.prefs.unreadable {
                    self.message="请先重新核对并应用配置。".into();
                    return None;
                }
                if self.prefs.needs_restore {
                    let saved=self.prefs.saved.as_ref()?.clone();
                    let line=self.event(Configure(saved.display(self.profile),String::new()),now)?;
                    self.prefs.pending=Some(saved);
                    self.prefs.restoring=true;
                    return Some(line);
                }
                self.form=Some(("listen".into(),String::new()));
                None
            }
            Configure(value,key) if self.phase==Idle && !self.standalone && self.prefs.pending.is_none() => {
                let Some((version,profile))=value.split_once('|').and_then(|(v,f)|Some((v,Profile::parse(f)?))) else {
                    self.invalid("请检查设置或重新打开设置窗口。");
                    return None;
                };
                let value=format!("{version}|{}",profile.fields);
                if value.len()>500 || version.parse::<u64>().ok()!=Some(self.profile) {
                    self.invalid("请检查设置或重新打开设置窗口。");
                    return None;
                }
                if !key.is_empty() && !vault::valid(&key) {
                    self.invalid(vault::INVALID);
                    return None;
                }
                let provider=profile.fields.split('|').next()?;
                let direct=matches!(provider,"local"|"codex"|"minicpm-live"|"minicpm-video");
                if direct && !key.is_empty() {
                    self.invalid("所选服务不接收 API Key。");
                    return None;
                }
                self.prefs.pending=Some(profile);
                if direct { return Some(format!("configure\t{value}")); }
                let request=format!("prepare\t{value}");
                self.pending=Some(vault::Request{form:value,key});
                self.message="正在检查设置和系统密钥库…".into();
                Some(request)
            }
            Media(data) if !self.save_failed && !self.prefs.needs_restore && matches!(self.phase,Idle|Running|Asking) &&
                (self.mode.contains("Realtime") || self.mode.contains("Gemini Live") || self.mode.contains("GPT-Live") || (self.external && data=="warm")) && data.len()<=2_010_000 &&
                !data.chars().any(char::is_control) => Some(format!("media\t{}\t{data}",self.profile)),
            _=>None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn private_settings_and_media_do_not_create_decisions() {
        let mut s=State::new();
        let now=Instant::now();
        s.receive("ready\t0\t1:codex+vision",now);
        assert_eq!(s.event(Event::Full,now).as_deref(),Some("settings"));
        assert!(s.event(Event::Configure("1|bad\nstop|||||1|1|0".into(),String::new()),now).is_none());
        assert!(s.event(Event::Media("a:test".into()),now).is_none());
        s.receive("service\t0\t2:realtime+vision",now);
        assert_eq!(s.event(Event::Media("begin".into()),now).as_deref(),Some("media\t2\tbegin"));
        s.event(Event::Ask("voice".into()),now);
        assert_eq!(s.event(Event::Media("v:test".into()),now).as_deref(),Some("media\t2\tv:test"));
        assert_eq!(s.phase,Phase::Asking);
        assert_eq!(s.id,1);
        assert!(s.step.is_none());
    }
    #[test]
    fn all_live_modes_gate_media_and_revoke_pending_steps() {
        let now=Instant::now();
        for provider in ["realtime","openai-live","gemini-live","gemini-duplex","qwen-live","doubao-live","minicpm-live","minicpm-video"] {
            let mut s=State::new();
            s.receive(&format!("service\t0\t7:{provider}+vision"),now);
            assert!(s.external);
            assert_eq!(s.event(Event::Media("begin".into()),now).as_deref(),Some("media\t7\tbegin"));
            assert_eq!(s.phase,Phase::Idle);
            s.event(Event::Ask("test".into()),now);
            s.event(Event::Stop,now);
            s.receive("step\t1\topen 7",now);
            assert!(s.step.is_none());
        }
    }
    #[test]
    fn all_goals_need_vision_and_only_stop_is_local() {
        for goal in ["打开浏览器","向下滚动","点击","搜索今天新闻","删除文件","输入 hello","what time is it"] {
            let mut s=State::new();
            let now=Instant::now();
            s.receive("ready\t0\tdrive",now);
            assert!(s.event(Event::Ask(goal.into()),now).is_none());
            assert_eq!(s.phase,Phase::Idle);
            s.receive("service\t0\t0:local+vision",now);
            let cmd=s.event(Event::Ask(goal.into()),now).unwrap();
            assert!(cmd.ends_with(goal));
            assert_eq!(s.phase,Phase::Asking);
            assert_eq!(s.event(Event::Ask(goal.into()),now),None);
            s.receive("approval\t1\tclick",now);
            assert_eq!(s.phase,Phase::Asking);
            s.event(Event::Stop,now);
            s.receive("step\t1\topen 7",now);
            assert_eq!(s.step,None);
            assert_eq!(s.phase,Phase::Idle);
        }
        assert!(stop_phrase("停止！"));
    }
    #[test]
    fn stale_steps_and_timeouts() {
        let mut s=State::new();
        let now=Instant::now();
        s.receive("ready\t0\tpreview",now);
        s.receive("service\t0\t0:local+vision",now);
        s.event(Event::Ask("a".into()),now);
        s.event(Event::Stop,now);
        s.event(Event::Ask("b".into()),now);
        s.receive("step\t1\topen 7",now);
        assert!(s.step.is_none());
        assert_eq!(s.expire(now+Duration::from_secs(91)),Some("stop\t2".into()));
        s.event(Event::Escape,now);
        s.event(Event::Escape,now);
        assert_eq!(s.phase,Phase::Locked);
        s.event(Event::Unlock,now);
        assert_eq!(s.phase,Phase::Idle);
    }
}

#[allow(dead_code)]
pub const SERVICES: [(&str,&str);8] = [
    ("local","本机视觉服务 · 127.0.0.1"), ("codex","Codex CLI · 已有登录"),
    ("openai","OpenAI"), ("anthropic","Anthropic"), ("gemini","Google Gemini"),
    ("qwen","通义千问 · 国际"), ("openrouter","OpenRouter"), ("custom","自定义 · AIRSTEP_API_BASE"),
];
