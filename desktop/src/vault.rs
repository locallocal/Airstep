// Only Apply and manual Resume start a request. The service validates public
// settings before we touch the OS vault. Never send a key back to the UI.
use std::sync::mpsc;

pub const MAX: usize = 2048;
pub type Result<T> = std::result::Result<T, &'static str>;
pub const DENIED: &str = "无法访问系统密钥库，请检查是否已解锁。未保存设置。";
pub const INVALID: &str = "API Key 需为 1 至 2048 个可见 ASCII 字符，不能含空格或换行。";
#[allow(dead_code)]
pub const UNAVAILABLE: &str = "需要可用的 libsecret 和已解锁的 Secret Service。未保存设置。";

pub fn valid(key: &str) -> bool {
    !key.is_empty() && key.len() <= MAX && key.bytes().all(|b| b.is_ascii_graphic())
}

pub fn account(provider: &str, scope: &str) -> Result<String> {
    match (provider, scope) {
        ("openai" | "realtime" | "openai-live", "") => Ok("openai".into()),
        ("gemini" | "gemini-live" | "gemini-duplex", "") => Ok("gemini".into()),
        ("anthropic" | "qwen" | "openrouter" | "doubao-live", "") => Ok(provider.into()),
        ("qwen-live", hash) if hash.len()==64 && hash.bytes().all(|b| b.is_ascii_hexdigit()) =>
            Ok(format!("qwen-live-{hash}")),
        ("custom", hash) if hash.len()==64 && hash.bytes().all(|b| b.is_ascii_hexdigit()) =>
            Ok(format!("custom-{hash}")),
        _ => Err("服务或密钥作用域无效。"),
    }
}

pub struct Request {
    pub form: String,
    pub key: String,
}

impl Request {
    pub fn start(self, scope: &str) -> Result<mpsc::Receiver<Result<String>>> {
        let provider = self.form.split('|').nth(1).unwrap_or("");
        let name = account(provider, scope)?;
        let (tx, rx) = mpsc::channel();
        std::thread::Builder::new().name("airstep-vault".into()).spawn(move || {
            let result = self.resolve(&name, platform);
            let _ = tx.send(result);
            #[cfg(not(test))]
            crate::native::wake();
        }).map_err(|_| DENIED)?;
        Ok(rx)
    }

    fn resolve(mut self, name:&str, store: impl FnOnce(&str,&str)->Result<Option<String>>) -> Result<String> {
        if !self.key.is_empty() && !valid(&self.key) { return Err(INVALID); }
        let found = store(name,&self.key)?;
        if self.key.is_empty() {
            if let Some(saved) = found {
                if !valid(&saved) { return Err(INVALID); }
                self.key = saved;
            }
        }
        // Only an absent entry allows the service to use its existing environment.
        Ok(format!("configure\t{}\t{}",self.form,self.key))
    }
}

// Native test builds must never access a real credential store.
#[cfg(any(test,feature="native-test"))]
fn platform(name:&str, key:&str)->Result<Option<String>> {
    use std::sync::Mutex;
    use std::collections::BTreeMap;
    static FIXTURE: Mutex<BTreeMap<String,String>> = Mutex::new(BTreeMap::new());
    let mut entries = FIXTURE.lock().map_err(|_| DENIED)?;
    if !key.is_empty() { entries.insert(name.into(),key.into()); }
    Ok(entries.get(name).cloned())
}

#[cfg(not(any(test,feature="native-test")))]
use crate::native::credential as platform;

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn isolated_accounts() {
        assert_eq!(account("openai",""),account("realtime",""));
        assert_eq!(account("openai-live",""),account("openai",""));
        assert_eq!(account("gemini-live",""),account("gemini",""));
        assert_eq!(account("gemini-duplex",""),account("gemini",""));
        assert_ne!(account("qwen-live",&"a".repeat(64)),account("qwen-live",&"b".repeat(64)));
        assert_ne!(account("qwen-live",&"a".repeat(64)),account("qwen",""));
        assert_ne!(account("doubao-live",""),account("gemini",""));
        assert_ne!(account("openai",""),account("gemini",""));
        assert_ne!(account("custom",&"0".repeat(64)),account("custom",&"a".repeat(64)));
        for key in ["custom","codex","local","minicpm-live","minicpm-video","qwen-live","unknown"] { assert!(account(key,"").is_err()); }
        assert!(account("openai","wrong").is_err());
    }
    #[test]
    fn store_replace_and_read_without_echo() {
        let request = |key:&str| Request{form:"config".into(),key:key.into()};
        for key in ["fixture-1","fixture-2"] {
            request(key).resolve("openai",platform).unwrap();
            assert!(request("").resolve("openai",platform).unwrap().ends_with(key));
            assert!(request("").resolve("unused",platform).unwrap().ends_with('\t'));
        }
        assert!(request("").resolve("x",|_,_|Err(DENIED)).is_err());
        assert!(request("").resolve("x",|_,_|Ok(Some("invalid\n".into()))).is_err());
        for key in ["bad\nstop","bad\tkey","bad key",&"x".repeat(MAX+1)] {
            assert!(request(key).resolve("x",|_,_|panic!("invalid key reached vault")).is_err());
        }
    }
}
