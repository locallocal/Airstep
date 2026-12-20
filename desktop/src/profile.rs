// Only the public part of an acknowledged native settings form goes to disk.
// Never persist the pipe version, a Configure command, credentials or mic state.
use std::{env, fs, io::{self, Read, Write}, path::{Path, PathBuf}};

#[derive(Clone, Debug, PartialEq)]
pub struct Profile {
    pub fields: String,
    // trigger, full display, short guard, compact, guide, discard, decision-only
    pub options: String,
    pub scope: String,
}

impl Profile {
    pub fn parse(form: &str) -> Option<Self> {
        if form.len()>510 || form.chars().any(char::is_control) { return None; }
        let mut fields: Vec<_> = form.split('|').collect();
        let options = if fields.len()==9 { fields.pop()? } else { "1000010" };
        if fields.len()!=8 || options.len()!=7 || !matches!(options.as_bytes()[0], b'0'..=b'2')
            || !options.bytes().skip(1).all(|b| matches!(b,b'0'|b'1'))
            || !fields[5..].iter().all(|v| matches!(*v,"0"|"1")) { return None; }
        Some(Self { fields: fields.join("|"), options: options.into(), scope: String::new() })
    }

    pub fn disconnected(&self) -> bool { self.fields=="local|||||0|0|0" }

    pub fn display(&self, version:u64) -> String {
        format!("{version}|{}|{}", self.fields,self.options)
    }

    fn load(path:&Path) -> io::Result<Self> {
        let mut data=String::new();
        fs::File::open(path)?.take(700).read_to_string(&mut data)?;
        let invalid=|| io::Error::from(io::ErrorKind::InvalidData);
        let (form,scope)=data.strip_prefix("v1|").and_then(|s|s.rsplit_once('|')).ok_or_else(invalid)?;
        if form.split('|').count()!=9 { return Err(invalid()); }
        let mut profile=Self::parse(form).ok_or_else(invalid)?;
        let f:Vec<_>=profile.fields.split('|').collect();
        let live=matches!(f[0],"realtime"|"openai-live"|"gemini-live"|"gemini-duplex"|"doubao-live"|"qwen-live"|"minicpm-live"|"minicpm-video");
        let valid_scope=match f[0] {
            "local"|"codex"|"minicpm-live"|"minicpm-video" => scope.is_empty(),
            provider => crate::vault::account(provider,scope).is_ok(),
        };
        if !valid_scope || (f[0]!="local" && (f[5]!="1" || f[6]!="1")) || live!=(f[7]=="1")
            || f[5]!=f[6] || ![f[2],f[3]].iter().all(|s|s.is_empty() || s.parse::<u16>().is_ok()) {
            return Err(invalid());
        }
        profile.scope=scope.into();
        Ok(profile)
    }

    fn save(&self,path:&Path) -> io::Result<()> {
        let dir=path.parent().ok_or(io::ErrorKind::InvalidInput)?;
        fs::create_dir_all(dir)?;
        let tmp=dir.join(format!(".desktop.{}.tmp",std::process::id()));
        let mut flags=fs::OpenOptions::new();
        flags.write(true).create_new(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            flags.mode(0o600);
        }
        let mut file=flags.open(&tmp)?;
        let result=(|| {
            write!(file,"v1|{}|{}|{}",self.fields,self.options,self.scope)?;
            file.sync_all()?;
            drop(file);
            fs::rename(&tmp,path)
        })();
        if result.is_err() { let _=fs::remove_file(tmp); }
        result
    }
}

#[derive(Default)]
pub struct Preferences {
    path: Option<PathBuf>,
    pub saved: Option<Profile>,
    pub pending: Option<Profile>,
    pub needs_restore: bool,
    pub restoring: bool,
    pub unreadable: bool,
}

impl Preferences {
    pub fn desktop() -> Self {
        #[cfg(target_os="macos")]
        let dir=env::var_os("HOME").map(|d|PathBuf::from(d).join("Library/Application Support/Airstep"));
        #[cfg(windows)]
        let dir=env::var_os("LOCALAPPDATA").map(|d|PathBuf::from(d).join("Airstep"));
        #[cfg(target_os="linux")]
        let dir=env::var_os("XDG_CONFIG_HOME").map(PathBuf::from).filter(|p|p.is_absolute())
            .or_else(||env::var_os("HOME").map(|d|PathBuf::from(d).join(".config")))
            .map(|d|d.join("airstep"));
        match dir.filter(|d|d.is_absolute()) {
            Some(dir)=>Self::open(dir.join("desktop.conf")),
            None=>Self { unreadable:true, ..Self::default() },
        }
    }

    pub fn open(path:PathBuf) -> Self {
        let result=Profile::load(&path);
        let unreadable=matches!(&result,Err(e) if e.kind()!=io::ErrorKind::NotFound);
        let saved=result.ok();
        Self { path:Some(path), needs_restore:saved.as_ref().is_some_and(|p|!p.disconnected()),
            saved, unreadable, ..Self::default() }
    }

    pub fn cancel(&mut self) {
        self.pending=None;
        self.restoring=false;
    }

    pub fn accept(&mut self) -> io::Result<bool> {
        let profile=self.pending.take().ok_or(io::ErrorKind::InvalidData)?;
        let restoring=std::mem::take(&mut self.restoring);
        if !restoring {
            if let Some(path)=&self.path { profile.save(path)?; }
            else if self.unreadable { return Err(io::ErrorKind::NotFound.into()); }
            self.unreadable=false;
            self.saved=Some(profile);
        }
        self.needs_restore=false;
        Ok(restoring)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::state::{State, Event};
    use std::time::Instant;

    #[test]
    fn malformed_or_wrong_scope_never_resumes() {
        let path=env::temp_dir().join(format!("invalid-{}.conf",std::process::id()));
        for record in ["v2|local|||||0|0|0|1000010|",
            "v1|custom|model||||1|1|0|1000010|",
            "v1|gemini-live|model||||1|1|0|1000010|",
            "v1|gemini-live|model||||1|1|1|1000010|\n",
            "v1|openai|model||||1|0|0|1000010|",
            "v1|codex|||||1|1|0|1300010|"] {
            fs::write(&path,record).unwrap();
            let mut state=State::new();
            state.prefs=Preferences::open(path.clone());
            assert!(state.prefs.unreadable && state.prefs.saved.is_none());
            state.receive("ready\t0\tpreview",Instant::now());
            assert!(state.event(Event::Resume,Instant::now()).is_none() && state.form.is_none());
        }
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn changed_destination_and_late_replies_cannot_start_listening() {
        let now=Instant::now();
        let mut s=State::new();
        let mut p=Profile::parse("custom|example||||1|1|0").unwrap();
        p.scope="a".repeat(64);
        s.prefs.saved=Some(p);
        s.prefs.needs_restore=true;
        s.receive("ready\t0\tpreview",now);
        let request=s.event(Event::Resume,now).unwrap();
        let reply=format!("prepared\t0\t{}|{}",request.strip_prefix("prepare\t").unwrap(),"b".repeat(64));
        s.receive(&reply,now);
        assert_eq!(s.form.take().unwrap().0,"invalid");
        assert!(!s.prefs.restoring && s.prefs.saved.is_none());
        assert!(s.event(Event::Resume,now).is_none() && s.form.is_none());
        let mut s=State::new();
        s.prefs.saved=Profile::parse("openai|fixture||||1|1|0");
        s.prefs.needs_restore=true;
        s.receive("ready\t0\tpreview",now);
        assert!(s.event(Event::Resume,now).unwrap().starts_with("prepare"));
        s.event(Event::Stop,now);
        s.receive("service\t0\t1:openai+vision",now);
        s.receive("saved\t0\t|",now);
        assert!(s.form.is_none() && s.prefs.needs_restore);
    }
}
