use super::*;
use std::ffi::{c_char, c_int, CStr, CString};

extern "C" {
    fn air_settings(kind:*const c_char, data:*const c_char);
    fn air_perform(step:*const c_char);
    #[cfg(not(test))]
    fn air_wake();
    fn air_run(callback: extern "C" fn(c_int, *const c_char));
    fn air_render(mode: *const c_char, text: *const c_char, idle: bool, locked: bool);
}

extern "C" fn action(code: c_int, input: *const c_char) {
    let event = match code {
        0 => None,
        // The AppKit target lends a NUL-terminated UTF-8 string for this call only.
        1 if !input.is_null() => Some(Event::Ask(unsafe {
            CStr::from_ptr(input).to_string_lossy().into_owned()
        })),
        2 => Some(Event::Abort),
        3 => Some(Event::Full),
        4 => Some(Event::Stop),
        5 => Some(Event::Collapse),
        6 => Some(Event::Escape),
        7 => Some(Event::Unlock),
        8 => Some(Event::Quit),
        9 | 10 if !input.is_null() => {
            let text = unsafe { CStr::from_ptr(input) }.to_string_lossy().into_owned();
            Some(if code==9 { Event::Media(text) } else { Event::Configure(text) })
        }
        _ => return,
    };
    dispatch(event);
}

pub fn render(mode: &str, text: &str, phase: Phase) {
    let mode = CString::new(mode).unwrap();
    let message = CString::new(text.replace('\0', " ")).unwrap();
    // air_render copies both strings synchronously on the AppKit main thread.
    unsafe {
        air_render(mode.as_ptr(), message.as_ptr(), phase == Phase::Idle,
                   phase == Phase::Locked);
    }
}

pub fn perform(step:&str) {
    if let Ok(value) = CString::new(step) { unsafe { air_perform(value.as_ptr()); } }
}

#[cfg(not(test))]
pub fn wake() { unsafe { air_wake() } }

pub fn run() -> io::Result<()> {
    unsafe { air_run(action) };
    Ok(())
}

#[no_mangle]
pub unsafe extern "C" fn air_stop_phrase(input: *const c_char) -> bool {
    !input.is_null() && CStr::from_ptr(input).to_str().is_ok_and(state::stop_phrase)
}


pub fn settings(kind:&str, data:&str) {
    if let (Ok(kind), Ok(data))=(CString::new(kind), CString::new(data)) {
        unsafe { air_settings(kind.as_ptr(), data.as_ptr()); }
    }
}
