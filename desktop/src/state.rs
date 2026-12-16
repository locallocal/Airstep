// The native client never interprets a task. Only stop/lock and transport
// transitions are local. A single outstanding observation owns each reply.
use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Phase { Starting, Idle, Asking, Running, Locked, Offline }

pub enum Event {
    #[allow(dead_code)]
    Resume,
    Ask(String), Configure(String), Media(String), Full, Abort, Stop, Collapse, Escape, Unlock, Quit,
}

pub struct State {
    pub phase: Phase,
    pub message: String,
    pub mode: &'static str,
    pub external: bool,
    pub standalone: bool,
    profile: u64,
    pub form: Option<(String, String)>,
    pub step: Option<String>,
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
            standalone:false, form:None, profile:0, step:None, mode:"启动中", external:false, id:0, deadline:None, escape:None }
    }

    fn reset(&mut self) {
        self.step = None;
        self.deadline = None;
        if self.phase != Phase::Locked { self.phase = Phase::Idle; }
    }

    pub fn offline(&mut self) {
        self.reset();
        self.phase = Phase::Offline;
        self.message = "本机服务已断开。请退出并重新启动。".into();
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
            }
            Some("service" | "ready") => {
                let Some((version,text))=text.split_once(':') else { return self.offline(); };
                let Ok(version)=version.parse::<u64>() else { return self.offline(); };
                self.profile=version;
                let provider = text.trim_end_matches("+vision");
                self.external = provider!="local";
                self.mode = if text=="realtime+vision" { "Computer Use · Realtime" } else if text.ends_with("+vision") { "Computer Use" } else { "未连接视觉模型" };
                self.reset();
                self.message = format!("服务设置 · {provider} · {}", self.mode);
            }
            Some(kind @ ("settings" | "invalid" | "saved")) if self.phase==Phase::Idle => {
                self.form = Some((kind.to_owned(), text.to_owned()));
                self.message = match kind {
                    "saved" => "服务设置已保存 · 请恢复监听",
                    "invalid" => text,
                    _ => "设置中 · 已暂停监听",
                }.into();
            }
            Some("stopped") => {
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
                Some("stop".into())
            }
            Stop | Collapse => {
                self.reset();
                if self.phase!=Locked { self.message="已停止。".into(); }
                Some("stop".into())
            }
            Unlock if self.phase==Locked => {
                self.phase=Idle;
                self.message="已解锁。".into();
                self.escape=None;
                None
            }
            Ask(text) if matches!(self.phase,Idle|Running) => {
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
            Configure(value) if self.phase==Idle && !self.standalone => {
                if value.len()<=500 && !value.chars().any(char::is_control) && value.split('|').count()==9 {
                    Some(format!("configure\t{value}"))
                } else {
                    self.form = Some(("invalid".into(), "请检查设置中的特殊字符或长度。".into()));
                    None
                }
            }
            Media(data) if matches!(self.phase,Idle|Running|Asking) &&
                (self.mode=="Computer Use · Realtime" || (self.external && data=="warm")) && data.len()<=2_010_000 &&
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
        assert!(s.event(Event::Configure("1|bad\nstop|||||1|1|0".into()),now).is_none());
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
        assert_eq!(s.expire(now+Duration::from_secs(91)),Some("stop".into()));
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
