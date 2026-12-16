"""Windows/X11 observation and action bridge, used only by native voice turns."""
import base64
import ctypes as c
import os
import platform
import subprocess
import sys
import threading
import time
from pathlib import Path

from .computer import Computer, PLACES
from .desktop import foreground, capabilities
from .planning import Action

# Fixed script, no user text or model output. Encode the primary display in memory.
WINDOWS = """
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
$r = [Windows.Forms.Screen]::PrimaryScreen.Bounds
$b = New-Object Drawing.Bitmap($r.Width,$r.Height)
$g = [Drawing.Graphics]::FromImage($b)
$g.CopyFromScreen($r.Location,[Drawing.Point]::Empty,$r.Size)
$scale = [Math]::Min(1,1280/[Math]::Max($r.Width,$r.Height))
$t = New-Object Drawing.Bitmap($b,[int]($r.Width*$scale),[int]($r.Height*$scale))
$m = New-Object IO.MemoryStream
$t.Save($m,[Drawing.Imaging.ImageFormat]::Jpeg)
[Console]::Write([Convert]::ToBase64String($m.ToArray()))
"""


def x11():
    # Isolate GTK initialization and native memory in a short-lived child.
    gtk = c.CDLL("libgtk-3.so.0")
    if not gtk.gtk_init_check(None,None):
        raise RuntimeError
    root = gtk.gdk_get_default_root_window
    root.restype = c.c_void_p
    window = c.c_void_p(root())
    width, height = gtk.gdk_window_get_width(window), gtk.gdk_window_get_height(window)
    if not window or min(width,height)<=0 or max(width,height)>16384:
        raise RuntimeError
    gtk.gdk_pixbuf_get_from_window.restype = c.c_void_p
    pixels = c.c_void_p(gtk.gdk_pixbuf_get_from_window(window,0,0,width,height))
    if not pixels:
        raise RuntimeError
    scale = min(1,1280/max(width,height))
    gtk.gdk_pixbuf_scale_simple.restype = c.c_void_p
    scaled = c.c_void_p(gtk.gdk_pixbuf_scale_simple(pixels,int(width*scale),int(height*scale),2))
    buf, length = c.c_void_p(), c.c_size_t()
    if not scaled or not gtk.gdk_pixbuf_save_to_buffer(scaled,c.byref(buf),c.byref(length),
                                                        b"jpeg",None,b"quality",b"70",None):
        raise RuntimeError
    return base64.b64encode(c.string_at(buf,length.value))


def capture(system):
    if system == "Windows":
        path = Path(os.environ["SystemRoot"])/"System32/WindowsPowerShell/v1.0/powershell.exe"
        args = [str(path),"-NoProfile","-NonInteractive","-Command",WINDOWS]
    else:
        args = [sys.executable,"-B","-m","airstep.portable","--frame"]
    return subprocess.check_output(args, timeout=6, stderr=subprocess.DEVNULL,
        creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0)).decode("ascii")


def launch(system, verb, value):
    if verb=="url":
        target = value
    elif verb=="open":
        name = PLACES[int(value)]
        if name=="browser":
            if system=="Windows":
                # No commands or extra shell arguments. Resolve the HTTPS association.
                buf, length = c.create_unicode_buffer(32768), c.c_ulong(32768)
                if c.windll.shlwapi.AssocQueryStringW(0x1000,2,"https","open",buf,c.byref(length)):
                    raise ValueError("未找到默认浏览器。")
                target = buf.value
            else:
                gio = c.CDLL("libgio-2.0.so.0")
                gio.g_app_info_get_default_for_uri_scheme.restype = c.c_void_p
                app = c.c_void_p(gio.g_app_info_get_default_for_uri_scheme(b"https"))
                if not app:
                    raise ValueError("未找到默认浏览器。")
                try:
                    if not gio.g_app_info_launch(app,None,None,None):
                        raise ValueError("浏览器启动失败。")
                finally:
                    gio.g_object_unref(app)
                return
        else:
            folder = Path.home() if name=="home" else Path.home()/name.capitalize()
            if not folder.is_dir():
                raise ValueError("未找到该目录。")
            target = str(folder)
    else:
        raise ValueError("不支持此动作。")
    if system=="Windows":
        os.startfile(target)
    else:
        subprocess.Popen(["/usr/bin/xdg-open",target],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)


def execute(session, model, goal, generation):
    system = platform.system()
    info = capabilities()
    if (os.getenv("AIRSTEP_DESKTOP_CONTROL")!="1" or system not in ("Windows","Linux")
            or not info["backend"] or not info["pynput"]):
        raise ValueError("需要屏幕采集、可用的键鼠驱动和 Windows 或 X11 桌面。")
    turn = Computer(model,goal,system)
    with session.lock:
        if session.active or session.generation!=generation or session.model is not model:
            raise ValueError("任务已失效。")
        cancel = session.active = threading.Event()

    def check():
        if cancel.is_set() or time.monotonic()>turn.deadline:
            raise ValueError("用户已接管或任务已超时。")

    try:
        with session.arm(cancel, direct=True) as send:
            old = None
            while True:
                check()
                target = foreground(system)
                frame = capture(system)
                end = time.monotonic()+3
                while frame==old and time.monotonic()<end:
                    if cancel.wait(.075):
                        check()
                    frame = capture(system)
                check()
                if not target or foreground(system)!=target:
                    raise ValueError("前台窗口已改变。")
                result = turn.decide(frame)
                check()
                if "reply" in result:
                    return result
                verb, value = result["step"].split(" ",1)
                if frame!=capture(system) or foreground(system)!=target:
                    raise ValueError("画面或窗口已变，已停止。")
                check()
                if verb in ("scroll","key"):
                    send(Action("press" if verb=="key" else verb,value))
                else:
                    send(None)  # recheck listeners and modifiers before the system call
                    launch(system,verb,value)
                old = frame
                cancel.wait(.08)
    finally:
        with session.lock:
            if session.active is cancel:
                session.active = None


if __name__=="__main__" and sys.argv[1:]==["--frame"] and os.getenv("AIRSTEP_DESKTOP_CONTROL")=="1":
    sys.stdout.buffer.write(x11())
