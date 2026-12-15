"""Native GTK3 indicator helper, with a legacy XEmbed fallback."""
import ctypes as c
import os
import sys

P = c.c_void_p
I = c.c_int
S = c.c_char_p
callbacks = []


def function(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype = result
    fn.argtypes = args
    return fn


def main():
    gtk = c.CDLL("libgtk-3.so.0")
    if not function(gtk, "gtk_init_check", I, P, P)(None, None):
        raise SystemExit("GTK display unavailable")
    menu = function(gtk, "gtk_menu_new", P)()
    connect = function(gtk, "g_signal_connect_data", c.c_ulong, P, S, P, P, P, I)
    quit_loop = function(gtk, "gtk_main_quit", None)

    def signal(widget, name, callback, *args):
        cb = c.CFUNCTYPE(None, *args)(callback)
        callbacks.append(cb)
        connect(widget, name, cb, None, None, 0)

    def action(name):
        def send(*args):
            print(name, flush=True)
            if name == "quit":
                quit_loop()
        return send

    for label, cmd in [("打开 Airstep", "open"), ("停止当前任务", "stop"), ("退出", "quit")]:
        entry = function(gtk, "gtk_menu_item_new_with_label", P, S)(label.encode())
        signal(entry, b"activate", action(cmd), P, P)
        function(gtk, "gtk_menu_shell_append", None, P, P)(menu, entry)
    function(gtk, "gtk_widget_show_all", None, P)(menu)
    icon = b"applications-utilities"
    for name in ("libayatana-appindicator3.so.1", "libappindicator3.so.1"):
        try:
            lib = c.CDLL(name)
        except OSError:
            continue
        item = function(lib, "app_indicator_new", P, S, S, I)(b"airstep", icon, 0)
        function(lib, "app_indicator_set_menu", None, P, P)(item, menu)
        function(lib, "app_indicator_set_status", None, P, I)(item, 1)
        break
    else:
        if os.environ.get("WAYLAND_DISPLAY"):
            raise SystemExit("Wayland requires an AppIndicator host")
        item = function(gtk, "gtk_status_icon_new_from_icon_name", P, S)(icon)
        function(gtk, "gtk_status_icon_set_tooltip_text", None, P, S)(item, b"Airstep")

        def popup(widget, button, timestamp, data):
            show = function(gtk, "gtk_menu_popup", None, P, P, P, P, P, I, c.c_uint)
            show(menu, None, None, gtk.gtk_status_icon_position_menu, widget, button, timestamp)

        signal(item, b"popup-menu", popup, P, c.c_uint, c.c_uint, P)
        signal(item, b"activate", action("open"), P, P)
    print("ready", flush=True)
    function(gtk, "gtk_main", None)()


if __name__ == "__main__":
    try:
        main()
    except (OSError, AttributeError) as exc:
        sys.exit(str(exc))
