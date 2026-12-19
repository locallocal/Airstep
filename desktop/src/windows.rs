// Win32 bindings kept local so the desktop has no crate or WebView runtime dependency.
use super::*;
use std::ffi::c_void;
use std::mem::{size_of, zeroed};
use std::ptr::{null, null_mut};

type Handle = *mut c_void;
const TRAY: u32 = 0x8001;
const WAKE: u32 = 0x8002;
static RECEIVER: std::sync::atomic::AtomicPtr<c_void> = std::sync::atomic::AtomicPtr::new(null_mut());
pub fn wake() {
    let hwnd = RECEIVER.load(std::sync::atomic::Ordering::Acquire);
    if !hwnd.is_null() { unsafe { PostMessageW(hwnd, WAKE, 0, 0); } }
}
const PERIOD: u32 = 0x0113;
const COMMAND: u32 = 0x0111;
const CLOSE: u32 = 0x0010;
const DESTROY: u32 = 2;
const FULL: usize = 103;
const STOP: usize = 104;
const HIDE: usize = 105;
const UNLOCK: usize = 106;
const QUIT: usize = 107;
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
    fn PostMessageW(hwnd: Handle, msg:u32, w:usize, l:isize) -> i32;
    fn PostQuitMessage(code: i32);
    fn DestroyWindow(hwnd: Handle) -> i32;
    fn GetDlgItem(hwnd: Handle, id: i32) -> Handle;
    fn IsWindowVisible(hwnd: Handle) -> i32;
    fn SetWindowTextW(hwnd: Handle, text: *const u16) -> i32;
    fn ShowWindow(hwnd: Handle, mode: i32) -> i32;
    fn SetForegroundWindow(hwnd: Handle) -> i32;
    fn SetTimer(hwnd: Handle, id: usize, ms: u32, callback: Handle) -> usize;
    fn LoadCursorW(module: Handle, id: *const u16) -> Handle;
    fn LoadImageW(instance: Handle, name: *const u16, kind: u32, w: i32, h: i32, flags: u32) -> Handle;
    fn CreateIcon(instance: Handle, w: i32, h: i32, planes: u8, bits: u8,
        and_mask: *const u8, xor_mask: *const u8) -> Handle;
    fn DestroyIcon(icon: Handle) -> i32;
    fn GetKeyState(code: i32) -> i16;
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

pub fn render(mode: &str, text: &str, _phase: Phase) {
    unsafe {
        SetWindowTextW(control(MODE), wide(&format!("Airstep    ·    {mode}")).as_ptr());
        SetWindowTextW(control(OUTPUT), wide(text).as_ptr());

    }
}

unsafe fn action(id: usize) {
    match id {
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
            }
        }
        TRAY if l == 0x205 => action(STOP),
        PERIOD | WAKE => dispatch(None),
        COMMAND if w >> 16 == 0 => action(w & 0xffff),
        CLOSE => action(HIDE),
        DESTROY => { RECEIVER.store(null_mut(), std::sync::atomic::Ordering::Release); tray(2); PostQuitMessage(0); }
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
            icon: LoadImageW(instance,1usize as *const u16,1,32,32,0x8000), cursor: LoadCursorW(null_mut(), 32512usize as *const u16),
            background: 16usize as Handle, menu: null(), name: name.as_ptr(),
        };
        if RegisterClassW(&class) == 0 { return Err(io::Error::last_os_error()); }
        TASKBAR = RegisterWindowMessageW(wide("TaskbarCreated").as_ptr());
        WINDOW = CreateWindowExW(0x80, name.as_ptr(), wide("Airstep").as_ptr(), 0x80c80000,
            0,0,410,225,null_mut(),null_mut(),instance,null_mut());
        if WINDOW.is_null() { return Err(io::Error::last_os_error()); }
        for (id, kind, text, x, y, width, height, extra) in [
            (MODE,"STATIC","Airstep",16,14,368,24,0u32),
            (111,"STATIC","Ctrl+R 恢复监听 · Esc 停止",16,137,368,20,0),
            (112,"STATIC","Ctrl+U 解锁 · Ctrl+M 设置 · Ctrl+Q 退出",16,158,368,20,0),
            (OUTPUT,"STATIC","正在连接本机助手…",16,47,368,82,0),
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
        ICON = LoadImageW(instance,1usize as *const u16,1,16,16,0);
        if ICON.is_null() {
            ICON = CreateIcon(instance,16,16,1,32,mask.as_ptr(),pixels.as_ptr().cast());
        }
        RECEIVER.store(WINDOW, std::sync::atomic::Ordering::Release);
        if ICON.is_null() || SetTimer(WINDOW,1,25,null_mut())==0 || !tray(0) {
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
            if !SETTINGS.is_null() && IsWindowVisible(SETTINGS)!=0 {
                if msg.msg==0x100 && msg.wparam==27 { hide_settings(); continue; }
                if IsDialogMessageW(SETTINGS,&mut msg)!=0 {continue;}
            }
            if msg.msg == 0x100 && (msg.lparam & (1<<30)) == 0 {
                if msg.wparam == 27 { dispatch(Some(Event::Escape)); continue; }
                if GetKeyState(17) < 0 {
                    match msg.wparam {
                        0x52 if SETTINGS.is_null() || IsWindowVisible(SETTINGS)==0 => { dispatch(Some(Event::Resume)); continue; }
                        0x55 => { action(UNLOCK); continue; }
                        0x4d => { action(FULL); continue; }
                        0x51 => { action(QUIT); continue; }
                        _ => {}
                    }
                }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        DestroyIcon(ICON);
        Ok(())
    }
}

extern "system" {
    fn GetWindowTextW(hwnd: Handle,text:*mut u16,len:i32)->i32;
    fn EnableWindow(hwnd: Handle,enable:i32)->i32;
    fn IsDialogMessageW(hwnd: Handle,msg:*mut Message)->i32;
}
static mut SETTINGS:Handle = null_mut();
static mut VERSION:u64 = 0;
unsafe fn field(n:i32)->Handle { GetDlgItem(SETTINGS,n) }
unsafe fn clear_key() {
    SetWindowTextW(field(8),wide("").as_ptr());
    SendMessageW(field(8),0xcd,0,0); // EM_EMPTYUNDOBUFFER
}
unsafe fn hide_settings() {
    clear_key();
    ShowWindow(SETTINGS,0);
}
unsafe fn select_service() {
    clear_key();
    EnableWindow(field(8),(SendMessageW(field(1),0x147,0,0)>=2) as i32);
    let local=SendMessageW(field(1),0x147,0,0)==0;
    EnableWindow(field(3),local as i32);
    EnableWindow(field(4),(!local) as i32);
    SendMessageW(field(4),0xf1,0,0);
    for i in [2,3] { SetWindowTextW(field(i),wide("").as_ptr()); }
}
unsafe extern "system" fn settings_proc(hwnd:Handle,msg:u32,w:usize,l:isize)->isize {
    match msg {
        CLOSE => hide_settings(),
        COMMAND if w==0x10001 => select_service(),
        COMMAND if w==7 => hide_settings(),
        COMMAND if w==6 => {
            let Some((id,_))=state::SERVICES.get(SendMessageW(field(1),0x147,0,0) as usize) else {return 0};
            let text=|n| {
                let mut buf=[0u16;130];
                let count=GetWindowTextW(field(n),buf.as_mut_ptr(),130);
                String::from_utf16_lossy(&buf[..count as usize])
            };
            let allow=SendMessageW(field(4),0xf0,0,0);
            let data=format!("{}|{id}|{}|{}|||{allow}|{allow}|0",VERSION as u64,text(2),text(3));
            let mut buf=[0u16;2050];
            let count=GetWindowTextW(field(8),buf.as_mut_ptr(),2050);
            let key=String::from_utf16_lossy(&buf[..count as usize]);
            buf.fill(0);
            clear_key();
            EnableWindow(field(6),0);
            SetWindowTextW(field(5),wide("正在检查并保存设置…").as_ptr());
            dispatch(Some(Event::Configure(data,key)));
        }
        _ => return DefWindowProcW(hwnd,msg,w,l),
    }
    0
}
unsafe fn build_settings()->bool {
    let instance=GetModuleHandleW(null());
    let name=wide("AirstepSettings");
    let class=WindowClass {style:0,proc:settings_proc,extra:0,window_extra:0,instance,
        icon:ICON,cursor:LoadCursorW(null_mut(),32512usize as *const u16),background:16usize as Handle,menu:null(),name:name.as_ptr()};
    if RegisterClassW(&class)==0 {return false;}
    SETTINGS=CreateWindowExW(0x10000,name.as_ptr(),wide("Airstep 设置").as_ptr(),0x00c80000,
        (GetSystemMetrics(0)-540)/2,(GetSystemMetrics(1)-543)/2,540,543,null_mut(),null_mut(),instance,null_mut());
    if SETTINGS.is_null() {return false;}
    for (id,kind,title,x,y,width,height,style) in [
        (11,"STATIC","模型与语音    ·    设置期间已暂停监听",24,22,465,24,0),
        (1,"COMBOBOX","",24,58,474,280,0x210003),
        (12,"STATIC","视觉模型",24,110,112,26,0),
        (2,"EDIT","",145,105,353,28,0x810080),
        (13,"STATIC","本机视觉端口",24,153,118,26,0),
        (3,"EDIT","",145,148,353,28,0x812000),
        (15,"STATIC","API Key",24,198,118,26,0),
        (8,"EDIT","",145,193,353,28,0x8100a0),
        (16,"STATIC","保存在 Windows 凭据管理器。留空复用，填写新值可替换。",24,233,474,40,0),
        (14,"STATIC","使用 Windows 默认听写语言。Codex 无需 API Key。",24,282,474,36,0),
        (4,"BUTTON","允许直接外发语音转写和全屏画面，无需唤醒，可能计费",24,324,474,30,0x10003),
        (5,"STATIC","",24,366,474,56,0),
        (7,"BUTTON","取消",292,435,98,34,0x10000),
        (6,"BUTTON","保存",400,435,98,34,0x10001),
    ] {
        let h=CreateWindowExW(0,wide(kind).as_ptr(),wide(title).as_ptr(),0x50000000|style,
            x,y,width,height,SETTINGS,id as Handle,instance,null_mut());
        if h.is_null() {return false;}
        SendMessageW(h,0x30,GetStockObject(17) as usize,1);
        if kind=="EDIT" {SendMessageW(h,0xc5,if id==8 {2049} else {128},0);}
    }
    for (_,title) in state::SERVICES { SendMessageW(field(1),0x143,0,wide(title).as_ptr() as isize); }
    true
}
pub fn settings(kind:&str,value:&str) {
    unsafe {
        if kind=="settings" {
            let f:Vec<_>=value.split('|').collect();
            if !matches!(f.len(),6|10) || (SETTINGS.is_null() && !build_settings()) {return;}
            VERSION=f[0].parse().unwrap_or(0);
            SendMessageW(field(1),0x14e,state::SERVICES.iter().position(|s|s.0==f[1]).unwrap_or(0),0);
            select_service();
            if f.len()==10 && f[6]=="1" && f[7]=="1" {
                SendMessageW(field(4),0xf1,1,0);
            }
            for i in [2,3] {SetWindowTextW(field(i),wide(f[i as usize]).as_ptr());}
            SetWindowTextW(field(5),wide("应用后记住共享选择。保存后按 Ctrl+R 恢复监听。").as_ptr());
            EnableWindow(field(6),1);
            ShowWindow(SETTINGS,5);
            SetForegroundWindow(SETTINGS);
        } else if matches!(kind,"saved"|"invalid") && !SETTINGS.is_null() {
            if value.starts_with("服务地址或工作空间已变化") { SendMessageW(field(4),0xf1,0,0); }
            if kind=="saved" {hide_settings();}
            else {EnableWindow(field(6),1); SetWindowTextW(field(5),wide(value).as_ptr());}
        }
    }
}

// The generic credential is persistent for the current user on this computer.
pub fn credential(account:&str,key:&str)->vault::Result<Option<String>> {
    #[repr(C)]
    struct Credential {
        flags:u32, kind:u32, target:*mut u16, comment:*mut u16,
        written:[u32;2], size:u32, blob:*mut u8, persist:u32, count:u32,
        attributes:Handle, alias:*mut u16, user:*mut u16,
    }
    #[link(name="advapi32")]
    extern "system" {
        fn CredReadW(target:*const u16,kind:u32,flags:u32,out:*mut *mut Credential)->i32;
        fn CredWriteW(cred:*const Credential,flags:u32)->i32;
        fn CredFree(buffer:Handle);
    }
    let mut target=wide(&format!("Airstep/api/{account}"));
    unsafe {
        if !key.is_empty() {
            let mut item:Credential=zeroed();
            item.kind=1; // CRED_TYPE_GENERIC
            item.target=target.as_mut_ptr();
            item.persist=2; // CRED_PERSIST_LOCAL_MACHINE
            item.size=key.len() as u32;
            item.blob=key.as_ptr() as *mut u8;
            if CredWriteW(&item,0)==0 {return Err(vault::DENIED);}
            return Ok(None);
        }
        let mut raw=null_mut();
        if CredReadW(target.as_ptr(),1,0,&mut raw)==0 {
            return if io::Error::last_os_error().raw_os_error()==Some(1168) {Ok(None)}
                   else {Err(vault::DENIED)};
        }
        if raw.is_null() {return Err(vault::DENIED);}
        let entry=&*raw;
        let n=entry.size as usize;
        let result=if entry.blob.is_null() || n==0 || n>vault::MAX {
            Err(vault::INVALID)
        } else {
            String::from_utf8(std::slice::from_raw_parts(entry.blob,n).to_vec()).map(Some).map_err(|_|vault::INVALID)
        };
        CredFree(raw.cast());
        result
    }
}
