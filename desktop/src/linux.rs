// GTK 3 and AppIndicator. Link to runtime sonames, no generated bindings or crate downloads.
use super::*;
use std::ffi::{c_char, c_int, c_void, CString};
use std::ptr::null_mut;
type P = *mut c_void;
type S = *const c_char;
type I = c_int;

#[link(name = "libgtk-3.so.0", kind = "dylib", modifiers = "+verbatim")]
extern "C" {
    fn gtk_init_check(argc: P, argv: P) -> I;
    fn gtk_main();
    fn gtk_main_quit();
    fn gtk_window_new(kind: I) -> P;
    fn gtk_window_set_icon_from_file(window: P, icon: S, error: P) -> I;
    fn gtk_window_set_title(window: P, title: S);
    fn gtk_window_set_position(window: P, position: I);
    fn gtk_window_set_resizable(window: P, resizable: I);
    fn gtk_window_set_skip_taskbar_hint(window: P, skip: I);
    fn gtk_window_present(window: P);
    fn gtk_container_set_border_width(container: P, size: u32);
    fn gtk_container_add(container: P, widget: P);
    fn gtk_box_new(orientation: I, spacing: I) -> P;
    fn gtk_box_pack_start(container: P, widget: P, expand: I, fill: I, padding: u32);
    fn gtk_label_new(text: S) -> P;
    fn gtk_label_set_text(label: P, text: S);
    fn gtk_label_set_line_wrap(label: P, wrap: I);
    fn gtk_label_set_line_wrap_mode(label: P, mode: I);
    fn gtk_label_set_max_width_chars(label: P, count: I);
    fn gtk_label_set_xalign(label: P, x: f32);
    fn gtk_widget_set_visible(widget: P, visible: I);
    fn gtk_widget_get_visible(widget: P) -> I;
    fn gtk_widget_show_all(widget: P);
    fn gtk_widget_set_size_request(widget: P, w: I, h: I);
    fn gtk_scrolled_window_new(h: P, v: P) -> P;
    fn gtk_menu_new() -> P;
    fn gtk_menu_item_new_with_label(text: S) -> P;
    fn gtk_menu_shell_append(menu: P, entry: P);
    fn gtk_status_icon_new_from_file(path: S) -> P;
    fn gtk_status_icon_set_tooltip_text(icon: P, text: S);
    fn gtk_status_icon_position_menu(menu: P, x: P, y: P, push_in: P, data: P);
    fn gtk_menu_popup(menu: P, parent: P, entry: P, pos: P, data: P, button: u32, time: u32);
}
#[link(name = "libgdk-3.so.0", kind = "dylib", modifiers = "+verbatim")]
extern "C" { fn gdk_event_get_keyval(event: P, value: *mut u32) -> I; }
#[link(name = "libgobject-2.0.so.0", kind = "dylib", modifiers = "+verbatim")]
extern "C" { fn g_signal_connect_data(widget: P, signal: S, callback: P, data: P, destroy: P, flags: I) -> usize; }
#[link(name = "libglib-2.0.so.0", kind = "dylib", modifiers = "+verbatim")]
extern "C" {
    fn g_idle_add(f: extern "C" fn(P) -> I, data: P) -> u32;
    fn g_timeout_add(ms: u32, f: extern "C" fn(P) -> I, data: P) -> u32; }
#[link(name = "dl")]
extern "C" {
    fn dlopen(file: S, flags: I) -> P;
    fn dlsym(lib: P, name: S) -> P;
}

// GObject references live for the lifetime of gtk_main, on the main thread only.
static mut WINDOW: P = null_mut();
static mut MODE: P = null_mut();
static mut TEXT: P = null_mut();

fn c(value: &str) -> CString { CString::new(value.replace('\0', " ")).unwrap() }

unsafe fn connect(widget: P, signal: &str, handler: P, data: P) {
    g_signal_connect_data(widget, c(signal).as_ptr(), handler, data, null_mut(), 0);
}

pub fn render(mode: &str, text: &str, _phase: Phase) {
    unsafe {
        gtk_label_set_text(MODE, c(&format!("Airstep    ·    {mode}")).as_ptr());
        gtk_label_set_text(TEXT, c(text).as_ptr());

    }
}

pub fn wake() {
    extern "C" fn receive(_: P) -> I {
        if unsafe { !TEXT.is_null() } { dispatch(None); }
        0
    }
    unsafe { g_idle_add(receive, null_mut()); }
}
extern "C" fn timer(_: P) -> I { dispatch(None); 1 }

unsafe extern "C" fn clicked(_: P, action: P) {
    match action as usize {
        2 if SETTINGS.is_null() || gtk_widget_get_visible(SETTINGS)==0 => dispatch(Some(Event::Resume)),
        3 => { dispatch(Some(Event::Full)); gtk_widget_set_visible(WINDOW, 0); }
        4 => dispatch(Some(Event::Stop)),
        5 => { dispatch(Some(Event::Collapse)); gtk_widget_set_visible(WINDOW, 0); }
        7 => dispatch(Some(Event::Unlock)),
        8 => { dispatch(Some(Event::Quit)); gtk_main_quit(); }
        9 => {
            if gtk_widget_get_visible(WINDOW) != 0 {
                clicked(null_mut(), 5usize as P);
            } else {
                gtk_window_present(WINDOW);
            }
        }
        _ => {}
    }
}

unsafe extern "C" fn close(_: P, _: P, _: P) -> I {
    clicked(null_mut(), 5usize as P);
    1
}

unsafe extern "C" fn key(_: P, event: P, _: P) -> I {
    let mut value = 0;
    if gdk_event_get_keyval(event, &mut value) != 0 {
        match value {
            0xff1b => dispatch(Some(Event::Escape)),
            0xffc6 => clicked(null_mut(),2usize as P),
            0xffc7 => dispatch(Some(Event::Unlock)),
            _ => return 0,
        }
        return 1;
    }
    0
}

unsafe extern "C" fn popup(icon: P, button: u32, time: u32, menu: P) {
    gtk_menu_popup(menu, null_mut(), null_mut(), gtk_status_icon_position_menu as P, icon, button, time);
}

unsafe fn indicator(menu: P, icon: S) -> bool {
    for name in ["libayatana-appindicator3.so.1", "libappindicator3.so.1"] {
        let lib = dlopen(c(name).as_ptr(), 2);
        if lib.is_null() { continue; }
        let create = dlsym(lib, c("app_indicator_new").as_ptr());
        let attach = dlsym(lib, c("app_indicator_set_menu").as_ptr());
        let show = dlsym(lib, c("app_indicator_set_status").as_ptr());
        if create.is_null() || attach.is_null() || show.is_null() { continue; }
        let create: unsafe extern "C" fn(S,S,I) -> P = std::mem::transmute(create);
        let attach: unsafe extern "C" fn(P,P) = std::mem::transmute(attach);
        let show: unsafe extern "C" fn(P,I) = std::mem::transmute(show);
        let item = create(c("airstep").as_ptr(), icon, 0);
        if item.is_null() { continue; }
        attach(item, menu);
        show(item, 1);
        return true;
    }
    false
}

unsafe fn pack(parent: P, child: P, expand: bool) {
    gtk_box_pack_start(parent, child, expand as I, 1, 0);
}

pub fn run() -> io::Result<()> {
    unsafe {
        if gtk_init_check(null_mut(), null_mut()) == 0 {
            return Err(io::Error::other("无法连接 GTK 图形会话"));
        }
        WINDOW = gtk_window_new(0);
        let base = root()?;
        let logo = if base.join("Airstep.png").is_file() {
            base.join("Airstep.png")
        } else { base.join("desktop/assets/Airstep.png") };
        let icon = c(&logo.to_string_lossy());
        gtk_window_set_icon_from_file(WINDOW, icon.as_ptr(), null_mut());
        gtk_window_set_title(WINDOW, c("Airstep").as_ptr());
        gtk_window_set_position(WINDOW, 2);
        gtk_window_set_resizable(WINDOW, 0);
        gtk_window_set_skip_taskbar_hint(WINDOW, 1);
        connect(WINDOW, "delete-event", close as P, null_mut());
        connect(WINDOW, "key-press-event", key as P, null_mut());
        let body = gtk_box_new(1, 12);
        gtk_container_set_border_width(body, 16);
        gtk_container_add(WINDOW, body);
        let head = gtk_box_new(0, 8);
        pack(body, head, false);
        MODE = gtk_label_new(c("Airstep").as_ptr());
        gtk_label_set_xalign(MODE, 0.0);
        pack(head, MODE, true);
        let scroll = gtk_scrolled_window_new(null_mut(), null_mut());
        gtk_widget_set_size_request(scroll, 365, 84);
        TEXT = gtk_label_new(c("").as_ptr());
        gtk_label_set_line_wrap(TEXT, 1);
        gtk_label_set_line_wrap_mode(TEXT, 2);
        gtk_label_set_max_width_chars(TEXT, 36);
        gtk_label_set_xalign(TEXT, 0.0);
        gtk_container_add(scroll, TEXT);
        pack(body, scroll, true);
        pack(body,gtk_label_new(c("F9 恢复监听 · Esc 停止 · F10 解锁").as_ptr()),false);
        gtk_widget_show_all(body);
        render("启动中", "正在连接本机助手…", Phase::Starting);
        let menu = gtk_menu_new();
        for (title, id) in [("展开或收起 Airstep", 9usize), ("模型与服务…", 3), ("停止任务", 4), ("恢复监听", 2), ("退出", 8)] {
            let item = gtk_menu_item_new_with_label(c(title).as_ptr());
            connect(item, "activate", clicked as P, id as P);
            gtk_menu_shell_append(menu, item);
        }
        gtk_widget_show_all(menu);
        if !indicator(menu, icon.as_ptr()) {
            if env::var_os("WAYLAND_DISPLAY").is_some() {
                return Err(io::Error::other("需要可用的 AppIndicator 和桌面托盘宿主"));
            }
            let item = gtk_status_icon_new_from_file(icon.as_ptr());
            gtk_status_icon_set_tooltip_text(item, c("Airstep").as_ptr());
            connect(item, "activate", clicked as P, 9usize as P);
            connect(item, "popup-menu", popup as P, menu);
        }
        g_timeout_add(25, timer, null_mut());
        if env::args().any(|s| s == "--show") {
            clicked(null_mut(), 9usize as P);
        }
        gtk_main();
        Ok(())
    }
}

extern "C" {
    fn gtk_entry_new() -> P;
    fn gtk_entry_set_visibility(widget:P,visible:I);
    fn gtk_entry_set_input_purpose(widget:P,purpose:I);
    fn gtk_entry_set_text(widget:P, value:S);
    fn gtk_entry_get_text(widget:P) -> S;
    fn gtk_entry_set_max_length(widget:P, length:I);
    fn gtk_combo_box_text_new() -> P;
    fn gtk_combo_box_text_append_text(widget:P, value:S);
    fn gtk_combo_box_set_active(widget:P, index:I);
    fn gtk_combo_box_get_active(widget:P) -> I;
    fn gtk_check_button_new_with_label(value:S) -> P;
    fn gtk_toggle_button_get_active(widget:P) -> I;
    fn gtk_toggle_button_set_active(widget:P, value:I);
    fn gtk_button_new_with_label(value:S) -> P;
    fn gtk_widget_set_sensitive(widget:P, value:I);
}

static mut SETTINGS:P = null_mut();
static mut PROVIDER:P = null_mut();
static mut FIELDS:[P;4] = [null_mut();4];
static mut SECRET:P = null_mut();
static mut SAVE:P = null_mut();
static mut SHARE:P = null_mut();
static mut NOTICE:P = null_mut();
static mut VERSION:u64 = 0;

unsafe extern "C" fn select_service(_:P, _:P) {
    let local = gtk_combo_box_get_active(PROVIDER)==0;
    gtk_entry_set_text(SECRET,c("").as_ptr());
    gtk_widget_set_sensitive(SECRET,(gtk_combo_box_get_active(PROVIDER)>=2) as I);
    gtk_widget_set_sensitive(SHARE, (!local) as I);
    gtk_toggle_button_set_active(SHARE, 0);
    gtk_widget_set_sensitive(FIELDS[1], local as I);
    for i in 0..2 { gtk_entry_set_text(FIELDS[i],c("").as_ptr()); }
}

unsafe extern "C" fn hide_settings(_:P, _:P) {
    gtk_entry_set_text(SECRET,c("").as_ptr());
    gtk_widget_set_visible(SETTINGS,0);
}
unsafe extern "C" fn close_settings(_:P,_:P,_:P)->I { hide_settings(null_mut(),null_mut()); 1 }
unsafe extern "C" fn save_settings(_:P,_:P) {
    let Some((id,_))=state::SERVICES.get(gtk_combo_box_get_active(PROVIDER) as usize) else {return};
    let text = |i:usize| std::ffi::CStr::from_ptr(gtk_entry_get_text(FIELDS[i])).to_string_lossy().into_owned();
    let allow = gtk_toggle_button_get_active(SHARE);
    let value = format!("{}|{id}|{}|{}|{}|{}|{allow}|{allow}|0",VERSION as u64,text(0),text(1),text(2),text(3));
    let key=std::ffi::CStr::from_ptr(gtk_entry_get_text(SECRET)).to_string_lossy().into_owned();
    gtk_entry_set_text(SECRET,c("").as_ptr());
    gtk_widget_set_sensitive(SAVE,0);
    gtk_label_set_text(NOTICE,c("正在检查并保存设置…").as_ptr());
    dispatch(Some(Event::Configure(value,key)));
}

unsafe fn build_settings() {
    SETTINGS=gtk_window_new(0);
    gtk_window_set_title(SETTINGS,c("Airstep 设置").as_ptr());
    gtk_window_set_position(SETTINGS, 1);
    connect(SETTINGS,"delete-event",close_settings as P,null_mut());
    let body=gtk_box_new(1,12);
    gtk_container_set_border_width(body,24);
    gtk_container_add(SETTINGS,body);
    let label=|text:&str| {
        let widget=gtk_label_new(c(text).as_ptr());
        gtk_label_set_xalign(widget,0.);
        widget
    };
    pack(body,label("模型与语音    ·    设置期间已暂停监听"),false);
    PROVIDER=gtk_combo_box_text_new();
    for (_,name) in state::SERVICES { gtk_combo_box_text_append_text(PROVIDER,c(name).as_ptr()); }
    pack(body,PROVIDER,false);
    for (i,title) in ["视觉模型","本机视觉端口","本机转写端口","转写模型"].iter().enumerate() {
        let row=gtk_box_new(0,10);
        let caption=label(title);
        gtk_widget_set_size_request(caption,110,30);
        pack(row,caption,false);
        FIELDS[i]=gtk_entry_new();
        gtk_entry_set_max_length(FIELDS[i],128);
        pack(row,FIELDS[i],true);
        pack(body,row,false);
    }
    let row=gtk_box_new(0,10);
    let caption=label("API Key");
    gtk_widget_set_size_request(caption,110,30);
    pack(row,caption,false);
    SECRET=gtk_entry_new();
    gtk_entry_set_visibility(SECRET,0);
    gtk_entry_set_input_purpose(SECRET,8); // GTK_INPUT_PURPOSE_PASSWORD
    gtk_entry_set_max_length(SECRET,2049);
    pack(row,SECRET,true);
    pack(body,row,false);
    pack(body,label("保存至 Secret Service。留空复用，填写新值可替换。"),false);
    connect(PROVIDER,"changed",select_service as P,null_mut());
    pack(body,label("语音使用 arecord 与本机转写服务。Codex 模型名可留空。"),false);
    SHARE=gtk_check_button_new_with_label(c("允许直接外发语音转写和全屏画面，无需唤醒，可能计费").as_ptr());
    pack(body,SHARE,false);
    NOTICE=label("");
    gtk_label_set_line_wrap(NOTICE,1);
    gtk_label_set_max_width_chars(NOTICE,48);
    pack(body,NOTICE,false);
    let actions=gtk_box_new(0,12);
    for (title,handler) in [("取消",hide_settings as P),("保存",save_settings as P)] {
        let btn=gtk_button_new_with_label(c(title).as_ptr());
        if title=="保存" {SAVE=btn;}
        connect(btn,"clicked",handler,null_mut());
        pack(actions,btn,true);
    }
    pack(body,actions,false);
    gtk_widget_show_all(body);
}

pub fn settings(kind:&str, value:&str) {
    unsafe {
        if kind=="settings" {
            let f:Vec<_>=value.split('|').collect();
            if !matches!(f.len(),6|10) {return;}
            if SETTINGS.is_null() {build_settings();}
            VERSION=f[0].parse().unwrap_or(0);
            gtk_combo_box_set_active(PROVIDER,state::SERVICES.iter().position(|s|s.0==f[1]).unwrap_or(0) as I);
            select_service(null_mut(),null_mut());
            if f.len()==10 && f[6]=="1" && f[7]=="1" {
                gtk_toggle_button_set_active(SHARE,1);
            }
            for i in 0..4 { gtk_entry_set_text(FIELDS[i],c(f[i+2]).as_ptr()); }
            gtk_label_set_text(NOTICE,c("应用后记住共享选择。保存后请从托盘恢复监听。").as_ptr());
            gtk_widget_set_sensitive(SAVE,1);
            gtk_window_present(SETTINGS);
        } else if matches!(kind,"saved"|"invalid") && !SETTINGS.is_null() {
            if value.starts_with("服务地址或工作空间已变化") { gtk_toggle_button_set_active(SHARE,0); }
            if kind=="saved" {hide_settings(null_mut(),null_mut());}
            else {gtk_widget_set_sensitive(SAVE,1); gtk_label_set_text(NOTICE,c(value).as_ptr()); }
        }
    }
}

// Load the distribution's libsecret only when the user saves a cloud service.
// No shell, command line secret, file fallback or dependency installation.
pub fn credential(account:&str,key:&str)->vault::Result<Option<String>> {
    use std::ffi::CStr;
    use std::sync::OnceLock;
    struct Lib {
        schema_new: unsafe extern "C" fn(S,I,...)->P,
        schema_unref: unsafe extern "C" fn(P),
        lookup: unsafe extern "C" fn(P,P,*mut P,...)->*mut c_char,
        store: unsafe extern "C" fn(P,S,S,S,P,*mut P,...)->I,
        free: unsafe extern "C" fn(*mut c_char),
    }
    static LIB:OnceLock<Option<Lib>>=OnceLock::new();
    extern "C" {fn g_error_free(err:P);}
    unsafe {
        let lib=LIB.get_or_init(||{
            let handle=dlopen(c("libsecret-1.so.0").as_ptr(),2);
            if handle.is_null() {return None;}
            macro_rules! bind {
                ($name:literal,$ty:ty) => {{
                    let ptr=dlsym(handle,c($name).as_ptr());
                    if ptr.is_null() {return None;}
                    std::mem::transmute::<P,$ty>(ptr)
                }}
            }
            Some(Lib {
                schema_new:bind!("secret_schema_new",unsafe extern "C" fn(S,I,...)->P),
                schema_unref:bind!("secret_schema_unref",unsafe extern "C" fn(P)),
                lookup:bind!("secret_password_lookup_sync",unsafe extern "C" fn(P,P,*mut P,...)->*mut c_char),
                store:bind!("secret_password_store_sync",unsafe extern "C" fn(P,S,S,S,P,*mut P,...)->I),
                free:bind!("secret_password_free",unsafe extern "C" fn(*mut c_char)),
            })
        }).as_ref().ok_or(vault::UNAVAILABLE)?;
        let attr=c("provider");
        let name=c(account);
        let end=std::ptr::null::<c_char>();
        let schema=(lib.schema_new)(c("local.airstep.Desktop.Api").as_ptr(),0,attr.as_ptr(),0i32,end);
        if schema.is_null() {return Err(vault::UNAVAILABLE);}
        let mut error=null_mut();
        let result=if key.is_empty() {
            let ptr=(lib.lookup)(schema,null_mut(),&mut error,attr.as_ptr(),name.as_ptr(),end);
            if ptr.is_null() {Ok(None)} else {
                let bytes=CStr::from_ptr(ptr).to_bytes();
                let result=String::from_utf8(bytes.to_owned()).map(Some).map_err(|_|vault::INVALID);
                (lib.free)(ptr);
                result
            }
        } else {
            let label=c(&format!("Airstep API Key · {account}"));
            let stored=(lib.store)(schema,end,label.as_ptr(),c(key).as_ptr(),
                                   null_mut(),&mut error,attr.as_ptr(),name.as_ptr(),end);
            if stored==0 {Err(vault::DENIED)} else {Ok(None)}
        };
        (lib.schema_unref)(schema);
        if !error.is_null() {g_error_free(error); return Err(vault::UNAVAILABLE);}
        result
    }
}
