"""AT-SPI text controls on X11. No shell, clipboard or layout remapping."""
import re
import sys
import time

from .input_worker import InputWorker

PRIVATE = re.compile(r"password|passcode|one.time.code|verification.code|credit.card|api.key|terminal|shell prompt|密码|验证码|支付|密钥|终端",re.I)


class LinuxInput:
    def __init__(self):
        import gi
        gi.require_version("Atspi","2.0")
        from gi.repository import Atspi
        from Xlib.display import Display
        self.api = Atspi
        Atspi.init()
        Atspi.set_timeout(150, 400)
        self.frames = None
        self.x = Display()
        self.root = self.x.screen().root
        self.pid_atom = self.x.intern_atom("_NET_WM_PID")
        self.field = self.window = self.snapshot = self.receipt = None

    def close(self):
        if self.frames:
            self.frames.close()
        self.x.close()
        self.field = self.window = self.snapshot = self.receipt = None

    def capture(self, guard):
        # Keep GTK in a separate process. Never open a display in a second
        # thread of the control service or initialize GTK for every snapshot.
        if self.frames is None:
            self.frames = InputWorker([sys.executable, "-B", "-m", "airstep.portable", "--frames"])
            if self.frames._request(None, guard) != "ready":
                raise ValueError("X11 画面采集不可用。")
        return self.frames._request("capture", guard)

    def _owner(self, target):
        win = self.x.create_resource_object("window", target)
        for _ in range(24):
            if not win or win.id==self.root.id:
                break
            prop = win.get_full_property(self.pid_atom, 0)
            if prop is not None and len(prop.value)==1:
                return int(prop.value[0])
            win = win.query_tree().parent
        return None

    def _states(self, node):
        node.clear_cache()
        return node.get_state_set()

    def _active(self, target):
        pid = self._owner(target)
        if not pid:
            return None
        desk = self.api.get_desktop(0)
        matches = []
        for i in range(min(desk.get_child_count(), 256)):
            app = desk.get_child_at_index(i)
            if not app or app.get_process_id()!=pid:
                continue
            for j in range(min(app.get_child_count(), 64)):
                window = app.get_child_at_index(j)
                if window and self._states(window).contains(self.api.StateType.ACTIVE):
                    matches.append(window)
        return matches[0] if len(matches)==1 else None

    def _editor(self, node):
        api = self.api
        if not node or node.get_role() not in (api.Role.ENTRY, api.Role.TEXT, api.Role.PARAGRAPH):
            return False
        if PRIVATE.search(node.get_name() or ""):
            return False
        states = self._states(node)
        if not all(states.contains(s) for s in (api.StateType.EDITABLE, api.StateType.ENABLED,
                                                api.StateType.SHOWING)):
            return False
        if not node.get_editable_text_iface() or not node.get_text_iface():
            return False
        for _ in range(32):
            if not node or node.get_role() in (api.Role.PASSWORD_TEXT,api.Role.TERMINAL):
                return False
            if node==self.window:
                return True
            node=node.get_parent()
        return False

    def _snapshot(self, field):
        if not self._editor(field) or not self._states(field).contains(self.api.StateType.FOCUSED):
            return None
        obj=field.get_text_iface()
        n=obj.get_character_count()
        if not 0<=n<=262144 or obj.get_n_selections()!=0:
            return None
        pos=obj.get_caret_offset()
        value=obj.get_text(0,n) if n else ""
        if not 0<=pos<=n or not isinstance(value,str) or len(value)!=n:
            return None
        return value,pos

    def _focused(self, guard):
        api=self.api
        if self.field and self._states(self.field).contains(api.StateType.FOCUSED) and self._editor(self.field):
            return self.field
        queue=[self.window]
        until=time.monotonic()+.18
        for i,node in enumerate(queue):
            if time.monotonic()>until or i>=512:
                break
            if not node:
                continue
            if not i%16:
                guard()
            states=self._states(node)
            if states.contains(api.StateType.FOCUSED):
                return node
            if node==self.window or states.contains(api.StateType.SHOWING):
                queue.extend(node.get_child_at_index(j) for j in range(min(node.get_child_count(),512-len(queue))))
        return None

    def observe(self, target, guard):
        guard()
        self.window=self._active(target)
        self.snapshot=None
        if not self.window:
            return "unknown"
        self.field=self._focused(guard)
        if self.field and (self.field.get_role() in (self.api.Role.PASSWORD_TEXT,self.api.Role.TERMINAL)
                           or PRIVATE.search(self.field.get_name() or "")):
            return "protected"
        self.snapshot=self._snapshot(self.field)
        if self.receipt and self.receipt!=(self.window,self.field,self.snapshot):
            raise ValueError("核对画面前输入目标或内容已变化。")
        self.receipt=None
        return "text" if self.snapshot else "unknown"

    def _point(self, value):
        point=list(map(int,value.split(",")))
        size=self.root.get_geometry()
        x,y=[int((n+.5)*w/1000) for n,w in zip(point,(size.width,size.height))]
        node=self.window
        for _ in range(32):
            if not node or node.get_role() in (self.api.Role.PASSWORD_TEXT,self.api.Role.TERMINAL):
                break
            component=node.get_component_iface()
            if not component or not component.contains(x,y,self.api.CoordType.SCREEN):
                break
            if self._editor(node):
                return node
            child=component.get_accessible_at_point(x,y,self.api.CoordType.SCREEN)
            if child==node:
                break
            node=child
        raise ValueError("所选位置没有可核对的输入框。")

    def perform(self, verb, value, guard):
        if not self.window or not self._states(self.window).contains(self.api.StateType.ACTIVE):
            raise ValueError("无法核对活动窗口。")
        if verb=="focus":
            node=self._point(value)
            guard()
            if not node.get_component_iface().grab_focus():
                raise ValueError("目标控件拒绝聚焦。")
            expected=None
        else:
            node=self.field
            if not self.snapshot or self._snapshot(node)!=self.snapshot:
                raise ValueError("输入目标、选区或内容已改变。")
            before,pos=self.snapshot
            expected=before[:pos]+value+before[pos:]
            obj=node.get_editable_text_iface()
            guard()
            if not obj.insert_text(pos,value,len(value.encode("utf-8"))):
                raise ValueError("控件拒绝写入，未重复输入。")
        end=time.monotonic()+.65
        while time.monotonic()<end:
            guard()
            if not self._states(self.window).contains(self.api.StateType.ACTIVE):
                break
            result=self._snapshot(node)
            if result and (expected is None or result[0]==expected):
                self.field=node
                self.receipt=(self.window,node,result)
                return
            time.sleep(.012)
        raise ValueError("未能核实聚焦或写入结果，未重复输入。")
