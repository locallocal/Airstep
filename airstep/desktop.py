"""Native input takeover guard and pointer/navigation events. Drivers are opt-in."""
import importlib.util
import os
import platform
import threading
import time
from contextlib import ExitStack, contextmanager

from .planning import parse


def backend(system, env):
    if system == "Linux":
        if env.get("WAYLAND_DISPLAY") or env.get("XDG_SESSION_TYPE", "").lower() != "x11":
            return None
        return "xorg" if env.get("DISPLAY") else None
    return {"Windows": "win32", "Darwin": "darwin"}.get(system)


def capabilities():
    system = platform.system()
    return {"system": system, "backend": backend(system, os.environ),
            "pynput": importlib.util.find_spec("pynput") is not None}


class Guard:
    """Prove both listeners work before dispatch. Never save typed characters."""
    def __init__(self, cancel, key):
        self.cancel = cancel
        self.key = key
        self.moved = False
        self.down = False
        self.ready = threading.Event()
        self.modifiers = set()
        self.echoes = []
        self.echo_until = 0

    def expect(self, action, xorg):
        # XTest events may be indistinguishable from physical input. Bound
        # the exception to the exact event sequence and a short time window.
        self.xorg = xorg
        self.echo_until = time.monotonic() + .2
        if action.verb == "press":
            key = getattr(self.key, action.arg)
            self.echoes = [("down", key), ("up", key)]
        elif action.verb == "click":
            self.echoes = [("left", True), ("left", False)]
        elif action.verb == "scroll":
            n = int(action.arg)
            self.echoes = [("wheel", 1 if n > 0 else -1)] * (abs(n) if xorg else 1)

    def echo(self, event, injected):
        if (self.echoes and self.echoes[0] == event and (injected or self.xorg)
                and time.monotonic() < self.echo_until):
            self.echoes.pop(0)
            return True
        return False

    def click(self, x, y, button, pressed, injected=False):
        if not self.echo((getattr(button, "name", ""), pressed), injected):
            self.activity()

    def scroll(self, x, y, dx, dy, injected=False):
        if dx or not dy or not self.echo(("wheel", 1 if dy > 0 else -1), injected):
            self.activity()

    def press(self, key, injected=False):
        if self.echo(("down", key), injected):
            return
        if key == self.key.esc or self.ready.is_set():
            self.cancel.set()
        elif self.down and key != self.key.f8:
            self.cancel.set()
        elif key == self.key.f8 and not injected and self.moved and not self.modifiers:
            self.down = True
        elif getattr(key, "name", "").split("_")[0] in {"ctrl", "alt", "shift", "cmd"}:
            self.modifiers.add(key)

    def release(self, key, injected=False):
        if self.echo(("up", key), injected):
            return
        self.modifiers.discard(key)
        if self.down and key == self.key.f8 and not injected:
            self.ready.set()
        elif self.down:
            self.cancel.set()

    def move(self, x, y, injected=False):
        if not injected:
            self.moved = True
        self.activity()

    def activity(self, *_):
        if self.down:
            self.cancel.set()


def emit(action, mouse, keyboard, cancel, healthy):
    """Single atomic gesture, no arbitrary strings, modifiers or absolute coordinates."""
    if parse(action.describe()) != action or not action.drivable:
        raise ValueError("该动作只允许预演。")
    if action.verb == "scroll":
        controller = mouse.Controller()
        if cancel.is_set() or not healthy():
            raise ValueError("已取消操作。")
        controller.scroll(0, int(action.arg))
        return
    if action.verb == "click":
        controller, button = mouse.Controller(), mouse.Button.left
    else:
        controller, button = keyboard.Controller(), getattr(keyboard.Key, action.arg)
    if cancel.is_set() or not healthy():
        raise ValueError("已取消操作。")
    try:
        controller.press(button)
    finally:
        controller.release(button)


def foreground(system):
    """Read only the active window identifier, never window contents or titles."""
    if system == "Windows":
        import ctypes
        current = ctypes.windll.user32.GetForegroundWindow
        current.restype = ctypes.c_void_p
        return current()
    if system == "Darwin":
        from AppKit import NSWorkspace
        import Quartz as q
        pid = NSWorkspace.sharedWorkspace().frontmostApplication().processIdentifier()
        windows = q.CGWindowListCopyWindowInfo(q.kCGWindowListOptionOnScreenOnly, 0)
        for item in windows or []:
            if item.get(q.kCGWindowOwnerPID) == pid and item.get(q.kCGWindowLayer) == 0:
                return pid, item[q.kCGWindowNumber]
        return None
    if system == "Linux":
        from Xlib.display import Display
        display = Display()
        try:
            return getattr(display.get_input_focus().focus, "id", None)
        finally:
            display.close()


def scroll_target_matches(system, target):
    """A native wheel event follows the pointer. Never scroll a different window."""
    if not target:
        return False
    if system == "Windows":
        import ctypes as c
        from ctypes.wintypes import POINT, HWND
        user = c.windll.user32
        point = POINT()
        if not user.GetCursorPos(c.byref(point)):
            return False
        user.WindowFromPoint.argtypes = [POINT]
        user.WindowFromPoint.restype = HWND
        user.GetAncestor.argtypes = [HWND, c.c_uint]
        user.GetAncestor.restype = HWND
        return user.GetAncestor(user.WindowFromPoint(point), 2) == target  # GA_ROOT
    if system == "Linux":
        from Xlib.display import Display
        display = Display()
        try:
            # The focused window can be a child of a reparenting window manager.
            window = display.screen().root
            for _ in range(32):
                reply = window.query_pointer()
                if not reply.same_screen or not reply.child:
                    return False
                window = reply.child
                if window.id == target:
                    return True
        finally:
            display.close()
    return False


def modifiers_down(system):
    if system == "Windows":
        import ctypes
        return any(ctypes.windll.user32.GetAsyncKeyState(k) & 0x8000
                   for k in (16, 17, 18, 91, 92))
    if system == "Linux":
        from Xlib.display import Display
        display = Display()
        try:
            return bool(display.screen().root.query_pointer().mask & 0x4d)
        finally:
            display.close()
    return True


@contextmanager
def armed(cancel, *, pin=False, direct=False):
    info = capabilities()
    if not info["backend"] or not info["pynput"]:
        raise ValueError("当前环境无法开启键鼠接管。")
    from pynput import keyboard, mouse

    if not all(cls.__module__.endswith("._" + info["backend"])
               for cls in (keyboard.Listener, mouse.Listener, keyboard.Controller, mouse.Controller)):
        raise ValueError("键鼠后端与当前系统不匹配。")
    guard = Guard(cancel, keyboard.Key)
    if direct:
        guard.down = True
        guard.ready.set()
    options = {}
    if direct and info["system"]=="Windows":
        from .windows_input import event_filter
        options["win32_event_filter"] = event_filter
    # Only the separate F8 workflow treats mouse activity as an interruption.
    listeners = [keyboard.Listener(on_press=guard.press, on_release=guard.release, **options)]
    if not direct:
        listeners.insert(0, mouse.Listener(on_move=guard.move, on_click=guard.click,
                                           on_scroll=guard.scroll))

    def healthy():
        return all(item.is_alive() and item.running and getattr(item, "IS_TRUSTED", True)
                   for item in listeners)

    with ExitStack() as cleanup:
        for listener in listeners:
            if cancel.is_set():
                raise ValueError("已取消操作。")
            listener.start()
            cleanup.callback(listener.stop)
        if direct:
            deadline = time.monotonic()+.5
            while not healthy():
                if cancel.wait(.005) or time.monotonic() > deadline:
                    raise ValueError("无法监听用户接管，已拒绝执行。")
        deadline = time.monotonic() + 15
        while not guard.ready.wait(0.04):
            if cancel.is_set():
                raise ValueError("已取消操作。")
            if time.monotonic() > deadline:
                raise ValueError("等待确认超时，没有执行。")
            if not all(item.is_alive() for item in listeners):
                raise ValueError("无法监听用户接管，已拒绝执行。")
        target = foreground(info["system"]) if pin else None

        def safe():
            return (healthy() and (not direct or not modifiers_down(info["system"])) and (not pin or (target and foreground(info["system"]) == target))
                    and not cancel.is_set())

        if cancel.wait(.025 if direct else 0.8) or not safe():
            raise ValueError("检测到用户接管或监听失效，已取消。")

        def send(action):
            if not safe():
                raise ValueError("监听失效、用户接管或前台窗口改变。")
            if direct and action is None:
                return
            guard.expect(action, info["backend"] == "xorg")
            if direct and action.verb == "scroll":
                current = foreground(info["system"])
                emit(action, mouse, keyboard, cancel,
                     lambda: safe() and scroll_target_matches(info["system"], current))
            else:
                emit(action, mouse, keyboard, cancel, safe)

        yield send


def drive(action, cancel):
    with armed(cancel) as send:
        send(action)
