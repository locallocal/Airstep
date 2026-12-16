"""A single, immutable approval and a stop-aware rendezvous with the capture page."""
import secrets
import threading
import time
from dataclasses import dataclass

from .planning import RISK


@dataclass(frozen=True)
class Approval:
    ticket: str
    expires: float
    actions: tuple
    task: str
    baseline: dict
    automatic: bool


def frame_key(frame):
    if not frame:
        return {}
    keys = ("source", "width", "height", "digest", "thumbnail", "sequence")
    return {k: frame[k] for k in keys if k in frame}


def same_scene(first, second):
    if first["digest"] == second["digest"]:
        return True
    a, b = first["thumbnail"], second["thumbnail"]
    # Permit small cursor/decoration differences, never a missing signature.
    if not a or len(a) != len(b):
        return False
    channels = 3 if len(a) == 64*36*3 else 1
    changed = 0
    for i in range(0, len(a), channels):
        if any(abs(a[i+k] - b[i+k]) > 20 for k in range(channels)):
            changed += 1
            if changed > len(a) // channels // 50:
                return False
    return True


def eligible(actions, reply, frame):
    return (frame and frame["source"] and not RISK.search(reply)
            and all(a.verb in ("scroll", "press") and a.drivable for a in actions))


class Run:
    def __init__(self, approval, cancel):
        self.approval = approval
        self.cancel = cancel
        self.lock = threading.Lock()
        self.request = None
        self.sample = None
        self.ready = threading.Event()
        self.status = "请移到目标窗口，按 F8 确认。"
        self.results = []
        self.sent = 0
        self.sequence = approval.baseline.get("sequence", 0)
        self.trace = []
        self.after_input = False
        self.deadline = time.monotonic() + 150

    def poll(self, ticket, request=None, frame=None):
        with self.lock:
            if ticket != self.approval.ticket:
                raise ValueError("该计划已失效。")
            if request is not None:
                if not self.request or request != self.request or not frame or self.cancel.is_set():
                    raise ValueError("无效或重复的画面。")
                if self.sequence and "sequence" not in frame:
                    raise ValueError("缺少共享画面序号。")
                if "sequence" in frame:
                    if frame["sequence"] <= self.sequence:
                        raise ValueError("检测到过期的共享画面。")
                    self.sequence = frame["sequence"]
                self.sample = frame
                self.request = None
                self.ready.set()
            return {"request": self.request, "afterInput": self.after_input, "status": self.status, "results": self.results.copy()}

    def check(self):
        if self.cancel.is_set() or time.monotonic() > self.deadline:
            raise ValueError("计划已中断或超时。")

    def capture(self, status):
        self.check()
        with self.lock:
            self.status = status
            self.ready.clear()
            self.sample = None
            self.request = secrets.token_urlsafe(16)
        deadline = time.monotonic() + 7
        while not self.ready.wait(.05):
            self.check()
            if time.monotonic() >= deadline:
                raise ValueError("没有收到新的共享画面。")
        self.check()
        frame = self.sample
        if any(frame[k] != self.approval.baseline[k] for k in ("source", "width", "height")):
            raise ValueError("共享源或画面尺寸已变化。")
        return frame

    def verify(self, model, action, before, after, final):
        # Stop releases native listeners even while a model response is pending.
        finished = threading.Event()
        outcome = []

        def evaluate():
            try:
                outcome.append(model.verify(self.approval.task, action.describe(), before,
                                            after, final=final))
            except Exception:
                outcome.append(None)
            finally:
                finished.set()

        threading.Thread(target=evaluate, daemon=True).start()
        while not finished.wait(.05):
            self.check()
        self.check()
        if not outcome[0]:
            raise ValueError("视觉模型未确认预期结果。")
        return outcome[0]

    def execute(self, send, model):
        baseline = self.approval.baseline
        for i, action in enumerate(self.approval.actions, 1):
            self.check()
            label = f"第 {i} 步 · {action.describe()}"
            started = time.monotonic()
            self.after_input = False
            before = self.capture(label + " · 核对目标")
            if not same_scene(baseline, before):
                raise ValueError("画面与计划不符，需重新规划。")
            self.check()
            checked = time.monotonic()
            send(action)
            self.sent += 1
            dispatched = time.monotonic()
            self.after_input = True
            after = self.capture(label + " · 获取结果")
            observed = time.monotonic()
            timing = {"step": i, "precheckMs": round(1000*(checked-started), 1),
                      "dispatchMs": round(1000*(dispatched-checked), 1),
                      "feedbackMs": round(1000*(observed-dispatched), 1)}
            self.trace.append(timing)
            if after["digest"] == before["digest"]:
                raise ValueError("画面没有变化，无法验证。")
            self.status = label + " · 视觉验证中"
            if model is None:
                return {"trace": self.trace, "reply": "画面发生变化。未连接视觉模型，无法判断是否成功。"}
            evidence = self.verify(model, action, before, after, i == len(self.approval.actions))
            timing["verifyMs"] = round(1000*(time.monotonic()-observed), 1)
            self.results.append(f"{label} · {evidence}")
            baseline = frame_key(after)
        return {"trace": self.trace, "reply": f"视觉模型确认了 {self.sent} 步的结果。", "results": self.results.copy()}
