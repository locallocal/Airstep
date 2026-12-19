"""Native-only opt-in realtime model. The helper owns the TLS WebSocket."""
import base64
import json
import os
import queue
import subprocess
import sys
import threading
import uuid
from collections import deque
from time import monotonic
from .timings import count, elapsed

from .computer import SYSTEM
from .providers import LocalModel

FAILED = "实时连接中断，未执行。请检查网络、Realtime 模型及额度。"


def packet(kind, **fields):
    return {"type":kind, **fields}


class Decision:
    def __init__(self, detail, image):
        self.detail, self.image = detail, image
        self.reply = queue.Queue()
        self.tag = uuid.uuid4().hex
        self.response_id = self.item = None
        self.queued = monotonic()
        self.started = self.first = self.cancelled = None
        self.cancel_sent = False


class Stream:
    """Serialize audio and goals, keep one optional frame, prioritize cancellation."""
    interleave_media = True
    failure = FAILED

    def __init__(self, proc):
        self.proc = proc
        self.audio = self.media = self.epoch = 0
        self.frames, self.items = [], []
        self.retired = deque(maxlen=16)
        self.cv = threading.Condition()
        self.ready, self.closed = threading.Event(), threading.Event()
        self.waiting = self.video = None
        self.authority = self.latest = 0
        self.ordered = deque()
        self.next_video = self.cost = 0
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=self._write, daemon=True).start()

    def close(self):
        with self.cv:
            if self.closed.is_set():
                return
            self.closed.set()
            self.ready.set()
            if self.waiting:
                self.waiting.reply.put(None)
                self.waiting = None
            for kind, data in self.ordered:
                if kind=="ask":
                    data.reply.put(None)
            self.ordered.clear()
            self.video = None
            self.cv.notify_all()
        if self.proc.poll() is None:
            self.proc.kill()

    def supersede(self):
        with self.cv:
            self.epoch += 1
            self.video = None
            for job in list(self.ordered):
                if job[0]=="ask":
                    self.ordered.remove(job)
                    job[1].reply.put(None)
            if self.waiting and not self.waiting.cancelled:
                self.waiting.cancelled = monotonic()
                self.waiting.reply.put(None)
            self.cv.notify_all()

    def enqueue(self, message):
        kind, value = message
        with self.cv:
            if self.closed.is_set():
                raise ValueError(self.failure)
            if kind=="v":
                stamp, image = value if isinstance(value,tuple) else (0,value)
                if stamp and stamp<=max(self.authority,self.latest):
                    count("video_duplicate")
                    return
                if self.video:
                    count("video_replaced")
                self.latest = stamp
                self.video = monotonic(),stamp,image
            else:
                if len(self.ordered)>=96:
                    self.close()
                    raise ValueError("实时连接积压，已停止。")
                if kind in ("ask","end"):
                    if self.video:
                        count("video_superseded")
                    self.video = None
                self.ordered.append(message)
            self.cv.notify_all()

    def _next(self):
        with self.cv:
            while not self.closed.is_set():
                now = monotonic()
                pending = self.waiting
                delay = 180
                if pending and not self.interleave_media:
                    # Serialize manual turns while letting protocol replies pass.
                    if self.ordered and self.ordered[0][0]=="receipt":
                        return self.ordered.popleft()
                    if not self.cv.wait(timeout=delay):
                        return
                    continue
                if pending and pending.cancelled:
                    delay = 3-(now-pending.cancelled)
                    if delay<=0:
                        count("cancel_timeout")
                        return
                    if pending.response_id and not pending.cancel_sent:
                        pending.cancel_sent=True
                        return "cancel",pending.response_id
                if self.ordered:
                    kind, value = self.ordered[0]
                    if kind not in ("ask","end") or pending is None:
                        self.ordered.popleft()
                        if kind=="ask":
                            self.waiting = value
                        return kind,value
                elif self.video:
                    if now>=self.next_video:
                        video,self.video = self.video,None
                        return "v",video
                    delay = min(delay,self.next_video-now)
                if not self.cv.wait(timeout=delay) and delay==180:
                    return

    def _send(self, event):
        data = json.dumps(event,ensure_ascii=False,separators=(",",":")).encode()+b"\n"
        self.proc.stdin.write(data)
        self.proc.stdin.flush()
        count("wire_bytes",len(data))

    def _write(self):
        try:
            self._send(packet("session.update", session=dict(
                type="realtime", output_modalities=["text"], tools=[],
                instructions=SYSTEM+" Only act on the latest explicit goal JSON. Audio and other frames "
                    "are supporting context. The last image in the goal message is authoritative.",
                audio={"input":{"format":{"type":"audio/pcm","rate":24000},"turn_detection":None}})))
            if not self.ready.wait(12):
                return
            while not self.closed.is_set():
                job = self._next()
                if not job:
                    break
                kind, value = job
                if kind=="cancel":
                    self._send(packet("response.cancel",response_id=value))
                elif kind=="delete":
                    self._send(packet("conversation.item.delete",item_id=value))
                elif kind=="a":
                    self.media += 1
                    if self.media>1250:
                        break
                    buf = base64.b64decode(value,validate=True)
                    if not 0<len(buf)<=48000 or len(buf)%2:
                        break
                    self.audio += len(buf)
                    self._send(packet("input_audio_buffer.append",audio=value))
                elif kind=="v":
                    queued,stamp,image = value
                    if monotonic()-queued>.45 or (stamp and stamp<=self.authority):
                        count("video_expired")
                        continue
                    if len(self.frames)>=4:
                        old = self.frames.pop(0)
                        with self.cv:
                            self.items.remove(old)
                        self._send(packet("conversation.item.delete",item_id=old))
                    start = monotonic()
                    elapsed("video_queue_to_send",queued)
                    self.frames.append(self._item([packet("input_image",image_url="data:image/jpeg;base64,"+image)]))
                    self.cost = .65*self.cost+.35*(monotonic()-start)
                    self.next_video = start+min(1.5,max(.5,self.cost*4))
                    count("video_sent")
                elif kind=="ask":
                    elapsed("decision_queue",value.queued)
                    if self.audio>=4800:
                        self._send(packet("input_audio_buffer.commit"))
                        self.audio = 0
                    value.item = self._item([packet("input_text",text=value.detail),
                                             packet("input_image",image_url=value.image)])
                    value.started = monotonic()
                    self._send(packet("response.create",response={"output_modalities":["text"],
                        "metadata":{"airstep_request":value.tag},"max_output_tokens":512}))
                elif kind=="end":
                    with self.cv:
                        items,self.items = self.items,[]
                    self._send(packet("input_audio_buffer.clear"))
                    for key in items:
                        self._send(packet("conversation.item.delete",item_id=key))
                    self.audio = self.media = 0
                    self.frames.clear()
        except (OSError, ValueError):
            pass
        finally:
            self.close()
            self.proc.stdin.close()

    def _item(self, content):
        key = "as_" + uuid.uuid4().hex[:20]
        with self.cv:
            self.items.append(key)
        self._send(packet("conversation.item.create",item=dict(id=key,type="message",role="user",content=content)))
        return key

    def _response(self, event):
        # Called under cv. Never let a late response complete the next request.
        kind = event["type"]
        response = event.get("response",{})
        rid = response.get("id") or event.get("response_id")
        if not isinstance(rid,str) or not rid:
            raise ValueError
        if rid in self.retired:
            return
        req = self.waiting
        if not req or not req.started:
            raise ValueError
        if kind=="response.created":
            if req.response_id or response["metadata"]["airstep_request"]!=req.tag:
                raise ValueError
            req.response_id=rid
            self.cv.notify_all()
            return
        if rid!=req.response_id:
            raise ValueError
        if kind=="response.output_text.delta":
            if not req.first and event.get("delta") and not req.cancelled:
                req.first = monotonic()
                elapsed("ttft",req.started)
                if req.captured:
                    elapsed("capture_to_first_accepted_token",req.captured)
            return
        status = response["status"]
        if req.cancelled:
            if status not in ("completed","cancelled"):
                raise ValueError
            elapsed("cancel_to_retired",req.cancelled,status)
            self.items.remove(req.item)
            for item in [req.item]+[x["id"] for x in response.get("output",[])]:
                self.ordered.appendleft(("delete",item))
        else:
            if status!="completed":
                raise ValueError
            messages = [i for i in response["output"] if i["type"]!="reasoning"]
            if len(messages)!=1 or messages[0]["type"]!="message":
                raise ValueError
            parts = messages[0]["content"]
            if len(parts)!=1 or parts[0]["type"]!="output_text" or len(parts[0]["text"])>8192:
                raise ValueError
            self.items.append(messages[0]["id"])
            if req.first:
                elapsed("decode",req.first)
            req.reply.put(parts[0]["text"])
        self.retired.append(rid)
        self.waiting = None
        self.cv.notify_all()

    def _read(self):
        try:
            with self.proc.stdout as stream:
                for line in stream:
                    data = json.loads(line)
                    kind = data["type"]
                    if kind=="error":
                        break
                    if kind=="session.updated":
                        session = data["session"]
                        if session["output_modalities"]!=["text"] or session["audio"]["input"]["turn_detection"] is not None:
                            break
                        self.ready.set()
                    with self.cv:
                        if kind=="input_audio_buffer.committed":
                            self.items.append(data["item_id"])
                        elif kind in ("response.created","response.output_text.delta","response.done"):
                            self._response(data)
        except (ValueError, KeyError, TypeError, AttributeError, OSError):
            pass
        finally:
            self.close()
            self.proc.wait()

    def decide(self, detail, image, *, stamp=0, epoch=None, captured=0):
        req = Decision(detail,image)
        req.captured=captured
        with self.cv:
            if epoch is not None and epoch!=self.epoch:
                raise ValueError("旧指令已取消。")
            self.authority=max(self.authority,stamp)
            self.enqueue(("ask",req))
        try:
            answer = req.reply.get(timeout=25)
        except queue.Empty:
            self.close()
            raise ValueError("实时决策超时，已停止。") from None
        if not answer or self.closed.is_set():
            raise ValueError("旧指令已取消。" if req.cancelled else self.failure)
        return answer


class Realtime(LocalModel):
    kind = "realtime"
    model_id = "gpt-realtime-2.1"
    provider = "OpenAI"
    key_env = "OPENAI_API_KEY"
    helper = "--realtime-stdio"
    scope = ""
    failure = FAILED

    def _stream(self, proc):
        return Stream(proc)

    def __init__(self, *, credential=None, preflight=False):
        super().__init__(None, self.model_id)
        if sys.platform!="darwin" or not os.getenv("AIRSTEP_VISION"):
            raise ValueError("实时音画当前需要 macOS 原生应用。")
        self._credential = None if preflight else credential or (os.getenv(self.key_env) if self.key_env else "")
        if not preflight and self.key_env and (not self._credential or len(self._credential)>2048 or
                              any(not 33<=ord(c)<=126 for c in self._credential)):
            raise ValueError(f"请填写有效的 {self.provider} API Key，Codex 登录无法代替。")
        self.stream = None
        self.active = False
        self.media_failure = None

    def media(self, data):
        if data=="begin":
            self.media_failure = None
            if self._credential is None:
                return
            if not self.stream or self.stream.closed.is_set():
                try:
                    proc = subprocess.Popen([os.environ["AIRSTEP_VISION"],self.helper],
                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                        env={})
                    line = self._credential + ("\t"+self.scope if self.scope else "")
                    proc.stdin.write(line.encode("ascii")+b"\n")
                    proc.stdin.flush()
                    self.stream = self._stream(proc)
                except OSError:
                    self.cancel()
                    return
            self.active = True
        elif self.active and self.stream:
            try:
                if data=="end":
                    self.active = False
                    self.stream.enqueue(("end",None))
                elif data.startswith("a:") and len(data)<=64002:
                    self.stream.enqueue(("a",data[2:]))
                elif data.startswith("v:") and len(data)<=2000030:
                    _, stamp, jpeg = data.split(":",2)
                    if not stamp.isdigit() or not jpeg.startswith("/9"):
                        raise ValueError
                    self.stream.enqueue(("v",(int(stamp),jpeg)))
                else:
                    self.cancel()
            except ValueError:
                # Audio can outlive the socket while the final transcript is pending.
                # Preserve its sanitized error until this turn reaches decide_desktop.
                if self.stream and self.stream.closed.is_set():
                    self.media_failure = self.stream.failure
                self.cancel()

    def supersede(self):
        if self.stream:
            self.stream.supersede()

    def stamp(self):
        return (self.stream, self.stream.epoch) if self.stream else None

    def decide_desktop(self, task, instructions, detail, image, *, ticket=None, frame=0, captured=0):
        stream = self.stream
        if not self.active or not stream:
            raise ValueError(self.media_failure or self.failure)
        if not ticket or ticket[0] is not stream:
            raise ValueError("旧指令已取消。")
        return stream.decide(detail,image,epoch=ticket[1],stamp=frame,captured=captured)

    def complete(self, payload):
        raise ValueError("实时音画仅接受原生语音指令。")

    def cancel(self):
        self.active = False
        if self.stream:
            self.stream.close()
            self.stream = None

    def close(self):
        self._credential = None
        self.cancel()
        super().close()
