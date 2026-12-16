use super::*;
use std::ffi::{c_char, c_int, CStr, CString};

extern "C" {
    fn air_run(callback: extern "C" fn(c_int, *const c_char));
    fn air_render(mode: *const c_char, text: *const c_char, idle: bool, confirm: bool, locked: bool);
}

extern "C" fn action(code: c_int, input: *const c_char) {
    let event = match code {
        0 => None,
        // The AppKit target lends a NUL-terminated UTF-8 string for this call only.
        1 if !input.is_null() => Some(Event::Ask(unsafe {
            CStr::from_ptr(input).to_string_lossy().into_owned()
        })),
        2 => Some(Event::Confirm),
        3 => Some(Event::Full),
        4 => Some(Event::Stop),
        5 => Some(Event::Collapse),
        6 => Some(Event::Escape),
        7 => Some(Event::Unlock),
        8 => Some(Event::Quit),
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
                   phase == Phase::Approval, phase == Phase::Locked);
    }
}

pub fn run() -> io::Result<()> {
    unsafe { air_run(action) };
    Ok(())
}
