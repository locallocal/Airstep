import base64
import hashlib
import secrets
import threading
import time

from .automation import Approval, Run, eligible, frame_key
from .desktop import armed
from .vision import guide
from .connections import CommandModel
from .planning import STOP, normalize, plan


def read_frame(frame):
    if frame is None:
        return None
    if not isinstance(frame, dict) or any(
        type(frame.get(k)) is not int or not 1 <= frame[k] <= 1280 for k in ("width", "height")
    ):
        raise ValueError("画面尺寸无效。")
    url = frame.get("url")
    prefix = "data:image/jpeg;base64,"
    if not isinstance(url, str) or not url.startswith(prefix):
        raise ValueError("只接受 JPEG 画面。")
    data = base64.b64decode(url[len(prefix):], validate=True)
    if not data.startswith(b"\xff\xd8") or not data.endswith(b"\xff\xd9"):
        raise ValueError("画面损坏。")
    source = frame.get("source", "")
    thumb = frame.get("thumbnail", "")
    if not isinstance(source, str) or len(source) > 128 or not isinstance(thumb, str):
        raise ValueError("画面来源无效。")
    thumbnail = base64.b64decode(thumb, validate=True)
    if thumbnail and len(thumbnail) not in (64 * 36, 64 * 36 * 3):
        raise ValueError("缩略图无效。")
    seq = frame.get("sequence")
    if "sequence" in frame and (type(seq) is not int or not 0 < seq < 2**53):
        raise ValueError("无效的画面序号。")
    return {**({"sequence": seq} if seq else {}), "source": source, "thumbnail": thumbnail, "url": url, "width": frame["width"], "height": frame["height"],
            "digest": hashlib.sha256(data).hexdigest(), "received": time.time()}


class Session:
    def __init__(self, model=None, executor=None, auto=False, arm=armed):
        self.auto = auto
        self.arm = arm
        self.run = None
        self.reader = None
        self.last_scroll = None
        self.model = model
        self.executor = executor
        self.lock = threading.Lock()
        self.active = None
        self.generation = 0
        self.pending = None
        self.history = []
        self.digest = None

    def stop(self, clear=False):
        with self.lock:
            self.generation += 1
            self.pending = None
            self.last_scroll = None
            if isinstance(self.model, CommandModel):
                self.model.cancel()
            if self.active:
                self.active.set()
            if clear:
                self.history.clear()
                self.digest = None
        return {"reply": "已停止。", "steps": [], "source": "stop"}

    def ask(self, text, frame=None, *, expected_generation=None):
        if not isinstance(text, str):
            raise ValueError("请输入文字。")
        if normalize(text) in STOP:
            return self.stop()
        with self.lock:
            if expected_generation is not None and expected_generation != self.generation:
                raise ValueError("该请求已取消。")
            if self.active:
                raise ValueError("请先停止当前操作。")
            self.generation += 1
            generation = self.generation
            self.pending = None
            history = self.history.copy()
            model = self.model
            previous, self.last_scroll = self.last_scroll, None
        started = time.monotonic()
        frame = read_frame(frame)
        guidance = guide(text.strip(), frame, self.reader) if self.reader else None
        if not guidance:
            if normalize(text) in {"再来一次", "再滚一次", "again", "再多一点", "a little more"}:
                if not previous or time.monotonic() > previous[1]:
                    raise ValueError("请先说明滚动方向。")
                amount = previous[0]
                if normalize(text) in {"再多一点", "a little more"}:
                    amount = 1 if amount > 0 else -1
                text = f"scroll {amount}"
            reply, actions, source = plan(text.strip(), frame, history, model)
        elapsed = round((time.monotonic() - started) * 1000, 1)
        with self.lock:
            if generation != self.generation:
                raise ValueError("该计划已取消。")
            if guidance:
                return dict(guidance, planMs=elapsed)
            if source == "direct" and len(actions) == 1 and actions[0].verb == "scroll":
                self.last_scroll = int(actions[0].arg), time.monotonic() + 45
            result = {"planMs": elapsed, "source": source, "steps": [a.describe() for a in actions]}
            if frame:
                result["changed"] = frame["digest"] != self.digest
                self.digest = frame["digest"]
            automatic = bool(self.auto and self.model and getattr(self.model, "images", True) and source == "model" and actions
                             and eligible(actions, reply, frame))
            direct = source == "direct" and len(actions) == 1 and actions[0].drivable
            if self.executor and (direct or automatic):
                token = secrets.token_urlsafe(24)
                visual = bool(frame and frame["source"])
                self.pending = Approval(token, time.monotonic() + 30, tuple(actions), text,
                                        frame_key(frame) if visual else {}, automatic)
                result.update(visual=visual, automatic=automatic)
                result["ticket"] = token
                reply = "等待确认，尚未执行。" + reply
            elif actions:
                reply = "未执行。当前不允许此操作。" + (reply or f"共 {len(actions)} 步。")
            if actions:
                result["summary"] = reply + "，然后".join(a.summary() for a in actions) + "。"
            if source == "model":
                self.history.extend([{"role": "user", "content": text},
                                     {"role": "assistant", "content": reply}])
                self.history = self.history[-8:]
            return dict(result, reply=reply)

    def progress(self, ticket, request=None, frame=None):
        with self.lock:
            run = self.run
        if not run:
            return {}
        return run.poll(ticket, request, read_frame(frame))

    def confirm(self, ticket):
        with self.lock:
            saved, self.pending = self.pending, None
            if (not self.executor or not saved or ticket != saved.ticket
                    or time.monotonic() >= saved.expires or self.active):
                raise ValueError("操作未授权或确认已过期。")
            self.active = threading.Event()
            cancel = self.active
            self.run = run = Run(saved, cancel) if saved.baseline else None
        try:
            if run:
                with self.arm(cancel, pin=True) as send:
                    verifier = self.model if getattr(self.model, "images", True) else None
                    return run.execute(send, verifier)
            self.executor(saved.actions[0], cancel)
            return {"reply": "已发出输入事件，请核实窗口中的结果。"}
        except ValueError as exc:
            if run:
                raise ValueError(f"已停止，发出 {run.sent} 步，验证通过 {len(run.results)} 步。{exc}") from None
            raise
        except Exception:
            raise ValueError("键鼠服务异常，请检查运行环境和权限。") from None
        finally:
            with self.lock:
                self.active = None
                self.run = None
