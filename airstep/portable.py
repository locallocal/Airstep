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


def x11_init():
    gtk = c.CDLL("libgtk-3.so.0")
    if not gtk.gtk_init_check(None,None):
        raise RuntimeError
    gtk.gdk_pixbuf_get_from_window.restype = c.c_void_p
    gtk.gdk_pixbuf_scale_simple.restype = c.c_void_p
    return gtk


def x11(gtk):
    root = gtk.gdk_get_default_root_window
    root.restype = c.c_void_p
    window = c.c_void_p(root())
    if not window:
        raise RuntimeError
    width, height = gtk.gdk_window_get_width(window), gtk.gdk_window_get_height(window)
    if min(width,height)<=0 or max(width,height)>16384:
        raise RuntimeError
    pixels = c.c_void_p(gtk.gdk_pixbuf_get_from_window(window,0,0,width,height))
    if not pixels:
        raise RuntimeError
    scale = min(1,1280/max(width,height))
    scaled = c.c_void_p(gtk.gdk_pixbuf_scale_simple(pixels,max(1,int(width*scale)),max(1,int(height*scale)),2))
    buf, length = c.c_void_p(), c.c_size_t()
    try:
        if not scaled or not gtk.gdk_pixbuf_save_to_buffer(scaled,c.byref(buf),c.byref(length),
                                                            b"jpeg",None,b"quality",b"70",None):
            raise RuntimeError
        return base64.b64encode(c.string_at(buf,length.value))
    finally:
        if buf:
            gtk.g_free(buf)
        if scaled:
            gtk.g_object_unref(scaled)
        gtk.g_object_unref(pixels)


def capture(system):
    if system != "Linux":
        raise ValueError("无法连接屏幕采集服务。")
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


def native_input(backend):
    if backend=="win32":
        from .windows_input import WindowsInput
        return WindowsInput()
    if backend=="xorg":
        try:
            from .linux_input import LinuxInput
            return LinuxInput()
        except (ImportError, ValueError, OSError):
            # Other existing desktop actions can still work without AT-SPI.
            return None
    return None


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
        if cancel.is_set():
            raise ValueError("键盘接管或任务已停止。")
        if time.monotonic()>turn.deadline:
            raise ValueError("任务已超时。")

    engine = None

    def snapshot():
        guard()
        image = engine.capture(guard) if engine else capture(system)
        guard()
        return image

    def guard():
        check()
        if not target or foreground(system)!=target:
            raise ValueError("前台窗口已改变，停止输入。")
        send(None)

    try:
        with session.arm(cancel, direct=True) as send:
            engine = native_input(info["backend"])
            old = None
            verified = False
            previous_target = None
            completed = []
            refreshes = 0
            while True:
                check()
                target = foreground(system)
                if verified and previous_target != target:
                    raise ValueError("输入后前台窗口已改变。")
                focus = engine.observe(target,guard) if engine else "unknown"
                if verified and focus != "text":
                    raise ValueError("核对画面前输入焦点已变化。")
                if focus=="protected":
                    raise ValueError("受保护的输入控件，任务已取消。")
                frame = snapshot()
                end = time.monotonic()+3
                while not verified and frame==old and time.monotonic()<end:
                    if cancel.wait(.075):
                        check()
                    frame = snapshot()
                check()
                if not target or foreground(system)!=target:
                    raise ValueError("前台窗口已改变。")
                result = turn.decide(frame,focus,input_verified=verified)
                verified=False
                check()
                if "reply" in result:
                    return result
                verb, value = result["step"].split(" ",1)
                # A bound editor is rechecked natively just before insertion.
                # For unbound proposals discard stale coordinates and plan again.
                if (verb!="type" or not engine) and frame!=snapshot():
                    if not engine or refreshes>=2:
                        raise ValueError("画面已变化，无法核对目标。")
                    check()
                    fresh = Computer(model, goal, system)
                    fresh.deadline = turn.deadline
                    if completed:
                        fresh.resume(completed)
                    turn = fresh
                    refreshes += 1
                    old = None
                    continue
                guard()
                check()
                if verb in ("focus","type"):
                    if not engine:
                        raise ValueError("系统输入接口不可用，请检查桌面辅助功能和 AT-SPI 服务。")
                    guard()
                    engine.perform(verb,value,guard)
                    guard()
                    previous_target=target
                    verified=True
                elif verb in ("scroll","key"):
                    send(Action("press" if verb=="key" else verb,value))
                else:
                    send(None)  # recheck listeners and modifiers before the system call
                    launch(system,verb,value)
                completed.append(result["step"])
                old = frame
                if not verified:
                    cancel.wait(.08)
    finally:
        with session.lock:
            if session.active is cancel:
                session.active = None
        if engine:
            engine.close()


if __name__=="__main__" and os.getenv("AIRSTEP_DESKTOP_CONTROL")=="1":
    if sys.argv[1:]==["--frame"]:
        sys.stdout.buffer.write(x11(x11_init()))
    elif sys.argv[1:]==["--frames"]:
        gtk = x11_init()
        print("ready", flush=True)
        for line in sys.stdin:
            if line.strip() != "capture":
                break
            sys.stdout.buffer.write(x11(gtk)+b"\n")
            sys.stdout.buffer.flush()
