import base64
import hashlib
import secrets
import threading
import time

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
    return {"url": url, "width": frame["width"], "height": frame["height"],
            "digest": hashlib.sha256(data).hexdigest(), "received": time.time()}


class Session:
    def __init__(self, model=None, executor=None):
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
            if self.active:
                self.active.set()
            if clear:
                self.history.clear()
                self.digest = None
        return {"reply": "已停止。", "steps": [], "source": "stop"}

    def ask(self, text, frame=None):
        if not isinstance(text, str):
            raise ValueError("请输入文字。")
        if normalize(text) in STOP:
            return self.stop()
        with self.lock:
            if self.active:
                raise ValueError("请先停止当前操作。")
            self.generation += 1
            generation = self.generation
            self.pending = None
            history = self.history.copy()
        frame = read_frame(frame)
        reply, actions, source = plan(text.strip(), frame, history, self.model)
        with self.lock:
            if generation != self.generation:
                raise ValueError("该计划已取消。")
            result = {"source": source, "steps": [a.describe() for a in actions]}
            if frame:
                result["changed"] = frame["digest"] != self.digest
                self.digest = frame["digest"]
            if (self.executor and source == "direct" and len(actions) == 1
                    and actions[0].drivable):
                token = secrets.token_urlsafe(24)
                self.pending = (token, time.monotonic() + 30, actions[0])
                result["ticket"] = token
                reply = "等待确认，尚未执行。"
            elif actions:
                reply = "仅预演，未执行。" + (reply or f"共 {len(actions)} 步。")
            if actions:
                result["spoken"] = reply + "，然后".join(a.spoken() for a in actions) + "。"
            if source == "model":
                self.history.extend([{"role": "user", "content": text},
                                     {"role": "assistant", "content": reply}])
                self.history = self.history[-8:]
            return dict(result, reply=reply)

    def confirm(self, ticket):
        with self.lock:
            saved, self.pending = self.pending, None
            if (not self.executor or not saved or ticket != saved[0]
                    or time.monotonic() >= saved[1] or self.active):
                raise ValueError("操作未授权或确认已过期。")
            self.active = threading.Event()
            cancel = self.active
        try:
            self.executor(saved[2], cancel)
            return {"reply": "已发出输入事件，请核实窗口中的结果。"}
        except ValueError:
            raise
        except Exception:
            raise ValueError("键鼠服务异常，请检查运行环境和权限。") from None
        finally:
            with self.lock:
                self.active = None
