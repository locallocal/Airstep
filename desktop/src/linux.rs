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
        2 => dispatch(Some(Event::Resume)),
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
            0xffc6 => dispatch(Some(Event::Resume)),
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
