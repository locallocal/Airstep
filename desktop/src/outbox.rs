// One ordered control/audio lane and one replaceable video slot. A newer
// authoritative observation supersedes every unsent background frame.
use std::collections::VecDeque;
use std::sync::{Condvar, Mutex};
use std::time::Instant;

#[derive(Default)]
struct Channels {
    ordered: VecDeque<String>,
    video: Option<(Instant, String)>,
    closed: bool,
}
#[derive(Default)]
pub struct Outbox {
    channels: Mutex<Channels>,
    ready: Condvar,
}
fn timing(name:&str, value:f64) {
    if std::env::var("AIRSTEP_TIMINGS").as_deref()==Ok("1") {
        eprintln!("transport {name}={value:.2}");
    }
}
impl Outbox {
    pub fn push(&self, line:String)->bool {
        let mut q=self.channels.lock().unwrap();
        if q.closed {return false;}
        let media=line.strip_prefix("media\t").and_then(|l|l.split_once('\t')).map(|(_,p)|p);
        if media.is_some_and(|p|p.starts_with("v:")) {
            if q.video.replace((Instant::now(),line)).is_some() { timing("video_replaced",1.); }
        } else {
            if line.starts_with("stop\t") || line=="quit" {
                q.ordered.retain(|s|s.starts_with("stop\t"));
                q.video=None;
            } else if line.starts_with("revise\t") {
                q.ordered.retain(|s|!s.starts_with("observe\t") && !s.starts_with("revise\t"));
                q.video=None;
            } else if line.starts_with("observe\t") || matches!(media,Some("begin"|"end")) {
                q.video=None;
            }
            if q.ordered.len()>=64 {return false;}
            q.ordered.push_back(line);
        }
        self.ready.notify_one();
        true
    }
    pub fn take(&self)->Option<String> {
        let mut q=self.channels.lock().unwrap();
        loop {
            if let Some(line)=q.ordered.pop_front() {return Some(line);}
            if let Some((when,line))=q.video.take() {
                let ms=when.elapsed().as_secs_f64()*1000.;
                timing("video_pipe_queue_ms",ms);
                if ms<450. {return Some(line);}
                timing("video_expired",1.);
            }
            if q.closed {return None;}
            q=self.ready.wait(q).unwrap();
        }
    }
    pub fn close(&self) {
        self.channels.lock().unwrap().closed=true;
        self.ready.notify_all();
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn newest_frame_only_and_audio_precedes_goal() {
        let q=Outbox::default();
        for line in ["media\t1\tv:first","media\t1\tv:last","media\t1\ta:pcm"] {assert!(q.push(line.into()));}
        assert_eq!(q.take().unwrap(),"media\t1\ta:pcm");
        assert_eq!(q.take().unwrap(),"media\t1\tv:last");
        for line in ["media\t1\tv:stale","observe\t1","revise\t2","observe\t3"] {q.push(line.into());}
        assert_eq!(q.take().unwrap(),"revise\t2");
        assert_eq!(q.take().unwrap(),"observe\t3");
        q.push("media\t1\ta:pcm".into());
        q.push("observe\t4".into());
        q.push("stop\t4".into());
        q.close();
        assert_eq!(q.take().unwrap(),"stop\t4");
        assert_eq!(q.take(),None);
    }
}
