use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Phase {
    Starting, Idle, Asking, Approval, Running, Locked, Offline,
}

pub enum Event {
    Ask(String), Confirm, Full, Stop, Collapse, Escape, Unlock, Quit,
}

pub struct State {
    pub phase: Phase,
    pub message: String,
    pub mode: &'static str,
    id: u64,
    deadline: Option<Instant>,
    escape: Option<Instant>,
}

impl State {
    pub fn new() -> Self {
        Self {
            phase: Phase::Starting, message: "正在连接本机助手…".into(),
            mode: "启动中", id: 0, deadline: None, escape: None,
        }
    }

    pub fn offline(&mut self) {
        self.phase = Phase::Offline;
        self.deadline = None;
        self.message = "本机服务已断开。请退出并重新启动。".into();
    }

    pub fn receive(&mut self, line: &str, now: Instant) {
        let mut parts = line.splitn(3, '\t');
        let kind = parts.next();
        let id = parts.next().and_then(|n| n.parse::<u64>().ok());
        let text = parts.next().unwrap_or("");
        if id != Some(self.id) || self.phase == Phase::Offline {
            return;
        }
        match kind {
            Some("ready") if self.phase == Phase::Starting => {
                self.mode = match text {
                    "preview" => "仅预演",
                    "drive" => "逐步确认",
                    "auto" => "计划确认",
                    _ => return self.offline(),
                };
                self.phase = Phase::Idle;
                self.message = "试试「现在几点了」或「向下滚动」。".into();
            }
            Some("stopped") if matches!(self.phase, Phase::Asking | Phase::Approval | Phase::Running) => {
                self.deadline = None;
                self.message = "已停止。".into();
                self.phase = Phase::Idle;
            }
            Some("result") if matches!(self.phase, Phase::Asking | Phase::Running) => {
                self.phase = Phase::Idle;
                self.message = text.to_owned();
            }
            Some("approval") if self.phase == Phase::Asking && self.mode != "仅预演" => {
                self.deadline = Some(now + Duration::from_secs(30));
                self.phase = Phase::Approval;
                self.message = format!("{text}\n确认后 15 秒内移到目标，松开修饰键并按 F8。F8 也会传给前台应用。");
            }
            _ => {}
        }
    }

    pub fn expire(&mut self, now: Instant) -> Option<String> {
        if self.deadline.is_some_and(|end| now >= end) {
            let cmd = self.event(Event::Stop, now);
            self.message = "确认已过期，请重新提交。".into();
            return cmd;
        }
        None
    }

    pub fn event(&mut self, event: Event, now: Instant) -> Option<String> {
        use Event::*;
        use Phase::*;
        if matches!(event, Quit) {
            return Some("quit".into());
        }
        if matches!(self.phase, Offline | Starting) {
            return None;
        }
        match event {
            Escape => {
                let double = self.escape.is_some_and(|t| now.duration_since(t) <= Duration::from_secs(1));
                self.escape = Some(now);
                if double {
                    self.phase = Locked;
                    self.message = "已锁定。请解锁后继续。".into();
                }
                self.event(Stop, now)
            }
            Stop | Collapse => {
                if self.phase != Locked {
                    self.phase = Idle;
                    self.message = "已停止。".into();
                }
                self.deadline = None;
                Some("stop".into())
            }
            Unlock if self.phase == Locked => {
                self.phase = Idle;
                self.message = "已解锁。".into();
                self.escape = None;
                None
            }
            Ask(text) if self.phase == Idle => {
                let text = text.trim();
                if text.is_empty() || text.chars().count() > 1000 || text.chars().any(char::is_control) {
                    self.message = "请输入单行指令，最多 1000 字。".into();
                    return None;
                }
                self.id += 1;
                self.message = "正在处理…".into();
                self.phase = Asking;
                Some(format!("ask\t{}\t{text}", self.id))
            }
            Confirm if self.phase == Approval => {
                if let Some(cmd) = self.expire(now) {
                    return Some(cmd);
                }
                self.deadline = None;
                self.id += 1;
                self.phase = Running;
                self.message = "切到目标，移动鼠标并按 F8。按 Esc 取消。".into();
                Some(format!("confirm\t{}", self.id))
            }
            Full if self.phase == Idle => Some("panel".into()),
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn connected(mode: &str) -> State {
        let mut s = State::new();
        s.receive(&format!("ready\t0\t{mode}"), Instant::now());
        s
    }

    #[test]
    fn preview_cannot_arm() {
        let mut s = connected("preview");
        let now = Instant::now();
        assert!(s.event(Event::Ask("click\nconfirm".into()), now).is_none());
        assert_eq!(s.event(Event::Ask("click".into()), now).unwrap(), "ask\t1\tclick");
        s.receive("approval\t1\tclick", now);
        assert!(s.event(Event::Confirm, now).is_none());
    }

    #[test]
    fn confirmation_is_explicit_and_once() {
        let mut s = connected("drive");
        let now = Instant::now();
        s.event(Event::Ask("click".into()), now);
        s.receive("approval\t1\tclick", now);
        assert!(s.event(Event::Full, now).is_none());
        assert_eq!(s.event(Event::Confirm, now).unwrap(), "confirm\t2");
        assert!(s.event(Event::Confirm, now).is_none());
        assert_eq!(s.event(Event::Collapse, now).unwrap(), "stop");
        s.receive("result\t2\tlate", now);
        assert_eq!(s.message, "已停止。");
    }

    #[test]
    fn expiry_locks_out_stale_tickets() {
        let mut s = connected("drive");
        let now = Instant::now();
        s.event(Event::Ask("click".into()), now);
        s.receive("approval\t1\tclick", now);
        assert_eq!(s.event(Event::Confirm, now + Duration::from_secs(31)).unwrap(), "stop");
        s.receive("stopped\t1\t", now);
        assert!(s.message.contains("过期"));
        assert_eq!(s.phase, Phase::Idle);
    }

    #[test]
    fn external_stop_and_delayed_replies_cannot_arm_a_new_request() {
        let mut s = connected("drive");
        let now = Instant::now();
        s.event(Event::Ask("click".into()), now);
        s.receive("approval\t1\tclick", now);
        s.receive("stopped\t1\t", now);
        assert_eq!(s.phase, Phase::Idle);
        assert!(s.event(Event::Confirm, now).is_none());
        s.event(Event::Ask("time".into()), now);
        s.receive("approval\t1\tclick", now);
        s.receive("stopped\t1\t", now);
        assert_eq!(s.phase, Phase::Asking);
        s.receive("result\t2\t现在是九点", now);
        assert_eq!(s.message, "现在是九点");
    }

    #[test]
    fn double_escape_and_dead_service() {
        let mut s = connected("drive");
        let now = Instant::now();
        s.event(Event::Escape, now);
        s.event(Event::Escape, now + Duration::from_millis(500));
        s.receive("stopped\t0\t", now);
        assert_eq!(s.phase, Phase::Locked);
        assert!(s.event(Event::Ask("click".into()), now).is_none());
        s.event(Event::Unlock, now);
        assert_eq!(s.phase, Phase::Idle);
        s.offline();
        assert!(s.event(Event::Full, now).is_none());
    }
}
