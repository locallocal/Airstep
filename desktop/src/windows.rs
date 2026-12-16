// Win32 bindings kept local so the desktop has no crate or WebView runtime dependency.
use super::*;
use std::ffi::c_void;
use std::mem::{size_of, zeroed};
use std::ptr::{null, null_mut};

type Handle = *mut c_void;
const TRAY: u32 = 0x8001;
const PERIOD: u32 = 0x0113;
const COMMAND: u32 = 0x0111;
const CLOSE: u32 = 0x0010;
const DESTROY: u32 = 2;
const SEND: usize = 101;
const CONFIRM: usize = 102;
const FULL: usize = 103;
const STOP: usize = 104;
const HIDE: usize = 105;
const UNLOCK: usize = 106;
const QUIT: usize = 107;
const INPUT: usize = 108;
const OUTPUT: usize = 109;
const MODE: usize = 110;

#[repr(C)]
struct WindowClass {
    style: u32,
    proc: unsafe extern "system" fn(Handle, u32, usize, isize) -> isize,
    extra: i32, window_extra: i32, instance: Handle, icon: Handle, cursor: Handle,
    background: Handle, menu: *const u16, name: *const u16,
}

#[repr(C)]
struct Message {
    hwnd: Handle, msg: u32, wparam: usize, lparam: isize, time: u32,
    point: [i32; 2], private: u32,
}

#[repr(C)]
struct Tray {
    size: u32, hwnd: Handle, id: u32, flags: u32, callback: u32, icon: Handle,
    tip: [u16; 128], state: u32, mask: u32, info: [u16; 256], version: u32,
    title: [u16; 64], info_flags: u32, guid: [u32; 4], balloon: Handle,
}

#[link(name="kernel32")]
extern "system" {
    fn GetModuleHandleW(name: *const u16) -> Handle;
}
#[link(name="shell32")]
extern "system" {
    fn Shell_NotifyIconW(action: u32, info: *const Tray) -> i32;
}
#[link(name="user32")]
extern "system" {
    fn RegisterClassW(class: *const WindowClass) -> u16;
    fn RegisterWindowMessageW(name: *const u16) -> u32;
    fn CreateWindowExW(ex: u32, class: *const u16, text: *const u16, style: u32,
        x: i32, y: i32, width: i32, height: i32, parent: Handle, id: Handle,
        instance: Handle, param: Handle) -> Handle;
    fn DefWindowProcW(hwnd: Handle, msg: u32, w: usize, l: isize) -> isize;
    fn GetMessageW(msg: *mut Message, hwnd: Handle, min: u32, max: u32) -> i32;
    fn TranslateMessage(msg: *const Message) -> i32;
    fn DispatchMessageW(msg: *const Message) -> isize;
    fn PostQuitMessage(code: i32);
    fn DestroyWindow(hwnd: Handle) -> i32;
    fn GetDlgItem(hwnd: Handle, id: i32) -> Handle;
    fn EnableWindow(hwnd: Handle, on: i32) -> i32;
    fn IsWindowVisible(hwnd: Handle) -> i32;
    fn SetWindowTextW(hwnd: Handle, text: *const u16) -> i32;
    fn GetWindowTextW(hwnd: Handle, dest: *mut u16, len: i32) -> i32;
    fn ShowWindow(hwnd: Handle, mode: i32) -> i32;
    fn SetForegroundWindow(hwnd: Handle) -> i32;
    fn SetFocus(hwnd: Handle) -> Handle;
    fn SetTimer(hwnd: Handle, id: usize, ms: u32, callback: Handle) -> usize;
    fn LoadCursorW(module: Handle, id: *const u16) -> Handle;
    fn CreateIcon(instance: Handle, w: i32, h: i32, planes: u8, bits: u8,
        and_mask: *const u8, xor_mask: *const u8) -> Handle;
    fn DestroyIcon(icon: Handle) -> i32;
    fn GetCursorPos(point: *mut [i32; 2]) -> i32;
    fn GetSystemMetrics(key: i32) -> i32;
    fn SetWindowPos(hwnd: Handle, after: Handle, x:i32, y:i32, w:i32, h:i32, flags:u32) -> i32;
    fn SendMessageW(hwnd: Handle, msg:u32, w:usize, l:isize) -> isize;
}
#[link(name="gdi32")]
extern "system" { fn GetStockObject(id: i32) -> Handle; }

fn wide(text: &str) -> Vec<u16> { text.encode_utf16().chain(Some(0)).collect() }

// Owned and accessed exclusively by the thread running the message loop.
static mut WINDOW: Handle = null_mut();
static mut TASKBAR: u32 = 0;
static mut ICON: Handle = null_mut();

unsafe fn tray(op: u32) -> bool {
    let mut info: Tray = zeroed();
    info.size = size_of::<Tray>() as u32;
    info.hwnd = WINDOW;
    info.icon = ICON;
    info.id = 1;
    info.flags = 7;
    info.callback = TRAY;
    let tip = wide("Airstep · 左键展开，右键停止");
    info.tip[..tip.len()].copy_from_slice(&tip);
    Shell_NotifyIconW(op, &info) != 0
}

unsafe fn control(id: usize) -> Handle { GetDlgItem(WINDOW, id as i32) }

pub fn render(mode: &str, text: &str, phase: Phase) {
    unsafe {
        SetWindowTextW(control(MODE), wide(&format!("Airstep    ·    {mode}")).as_ptr());
        SetWindowTextW(control(OUTPUT), wide(text).as_ptr());
        for id in [INPUT, SEND, FULL] { EnableWindow(control(id), (phase == Phase::Idle) as i32); }
        ShowWindow(control(CONFIRM), if phase == Phase::Approval {5} else {0});
        ShowWindow(control(UNLOCK), if phase == Phase::Locked {5} else {0});
    }
}

unsafe fn action(id: usize) {
    match id {
        SEND => {
            let mut text = [0u16; 2048];
            let len = GetWindowTextW(control(INPUT), text.as_mut_ptr(), 2048);
            dispatch(Some(Event::Ask(String::from_utf16_lossy(&text[..len as usize]))));
            SetWindowTextW(control(INPUT), wide("").as_ptr());
        }
        CONFIRM => dispatch(Some(Event::Confirm)),
        FULL => { dispatch(Some(Event::Full)); ShowWindow(WINDOW, 0); }
        STOP => dispatch(Some(Event::Stop)),
        UNLOCK => dispatch(Some(Event::Unlock)),
        HIDE => { dispatch(Some(Event::Collapse)); ShowWindow(WINDOW, 0); }
        QUIT => { dispatch(Some(Event::Quit)); DestroyWindow(WINDOW); }
        _ => {}
    }
}

unsafe extern "system" fn proc(hwnd: Handle, msg: u32, w: usize, l: isize) -> isize {
    match msg {
        TRAY if l == 0x202 => {
            if IsWindowVisible(hwnd) != 0 {
                action(HIDE);
            } else {
                let mut p = [0,0];
                GetCursorPos(&mut p);
                let x = (p[0]-210).clamp(0, (GetSystemMetrics(0)-410).max(0));
                let y = (p[1]-290).clamp(0, (GetSystemMetrics(1)-290).max(0));
                SetWindowPos(hwnd, null_mut(), x, y, 0, 0, 1);
                ShowWindow(hwnd, 5);
                SetForegroundWindow(hwnd);
                SetFocus(control(INPUT));
            }
        }
        TRAY if l == 0x205 => action(STOP),
        PERIOD => dispatch(None),
        COMMAND if w >> 16 == 0 => action(w & 0xffff),
        CLOSE => action(HIDE),
        DESTROY => { tray(2); PostQuitMessage(0); }
        _ if TASKBAR != 0 && msg == TASKBAR => { if !tray(0) { action(QUIT); } }
        _ => return DefWindowProcW(hwnd, msg, w, l),
    }
    0
}

pub fn run() -> io::Result<()> {
    unsafe {
        let instance = GetModuleHandleW(null());
        let name = wide("AirstepDesktopPanel");
        let class = WindowClass {
            style: 0, proc, extra: 0, window_extra: 0, instance,
            icon: null_mut(), cursor: LoadCursorW(null_mut(), 32512usize as *const u16),
            background: 16usize as Handle, menu: null(), name: name.as_ptr(),
        };
        if RegisterClassW(&class) == 0 { return Err(io::Error::last_os_error()); }
        TASKBAR = RegisterWindowMessageW(wide("TaskbarCreated").as_ptr());
        WINDOW = CreateWindowExW(0x80, name.as_ptr(), wide("Airstep").as_ptr(), 0x80c80000,
            0,0,410,280,null_mut(),null_mut(),instance,null_mut());
        if WINDOW.is_null() { return Err(io::Error::last_os_error()); }
        for (id, kind, text, x, y, width, height, extra) in [
            (MODE,"STATIC","Airstep",16,14,200,24,0u32),
            (STOP,"BUTTON","停止",244,9,68,28,0),
            (HIDE,"BUTTON","收起",316,9,68,28,0),
            (OUTPUT,"EDIT","正在连接本机助手…",16,47,368,82,0x200844),
            (INPUT,"EDIT","",16,143,278,32,0x800080),
            (SEND,"BUTTON","发送",304,143,80,32,0),
            (FULL,"BUTTON","语音与屏幕…",16,192,130,32,0),
            (CONFIRM,"BUTTON","确认这一步",154,192,130,32,0),
            (UNLOCK,"BUTTON","解除锁定",154,192,130,32,0),
            (QUIT,"BUTTON","退出",304,192,80,32,0),
        ] {
            let h = CreateWindowExW(0, wide(kind).as_ptr(), wide(text).as_ptr(), 0x50000000 | extra,
                x,y,width,height,WINDOW,id as Handle,instance,null_mut());
            if h.is_null() { return Err(io::Error::last_os_error()); }
            SendMessageW(h, 0x30, GetStockObject(17) as usize, 1);
        }
        render("启动中", "正在连接本机助手…", Phase::Starting);
        let mut mask = [0xffu8; 32];
        let mut pixels = [0u32; 256];
        for y in 1..15 {
            for x in 0..16 {
                if (x as i32 * 2 - 15).abs() <= y as i32 && !(x>=8 && x<=10 && y>8) {
                    mask[y*2+x/8] &= !(128 >> (x%8));
                    pixels[y*16+x] = 0xff16b29c;
                }
            }
        }
        ICON = CreateIcon(instance,16,16,1,32,mask.as_ptr(),pixels.as_ptr().cast());
        if ICON.is_null() || SetTimer(WINDOW,1,80,null_mut())==0 || !tray(0) {
            return Err(io::Error::last_os_error());
        }
        if env::args().any(|s| s == "--show") {
            proc(WINDOW, TRAY, 0, 0x202);
        }
        let mut msg: Message = zeroed();
        loop {
            let status = GetMessageW(&mut msg, null_mut(), 0, 0);
            if status < 0 { return Err(io::Error::last_os_error()); }
            if status == 0 { break; }
            if msg.msg == 0x100 && (msg.lparam & (1<<30)) == 0 {
                if msg.wparam == 27 { dispatch(Some(Event::Escape)); continue; }
                if msg.wparam == 13 && msg.hwnd == control(INPUT) { action(SEND); continue; }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        DestroyIcon(ICON);
        Ok(())
    }
}
