// The native client never interprets a task. Only stop/lock and transport
// transitions are local. A single outstanding observation owns each reply.
use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Phase { Starting, Idle, Asking, Running, Locked, Offline }

pub enum Event {
    #[allow(dead_code)]
    Resume,
    Ask(String), Full, Abort, Stop, Collapse, Escape, Unlock, Quit,
}

pub struct State {
    pub phase: Phase,
    pub message: String,
    pub mode: &'static str,
    pub external: bool,
    pub standalone: bool,
    profile: u64,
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
            standalone:false, profile:0, step:None, mode:"启动中", external:false, id:0, deadline:None, escape:None }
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
                self.mode = if text.ends_with("+vision") { "Computer Use" } else { "未连接视觉模型" };
                self.reset();
                self.message = format!("服务设置 · {provider} · {}", self.mode);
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
                if self.mode!="Computer Use" || self.standalone {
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
            Full if self.phase==Idle => Some("panel".into()),
            _=>None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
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
