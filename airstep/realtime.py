"""Native-only opt-in realtime model. The helper owns the TLS WebSocket."""
import base64
import json
import os
import queue
import subprocess
import sys
import threading
import uuid

from .computer import SYSTEM
from .providers import LocalModel

FAILED = "实时连接中断，未执行。请检查网络、Realtime 模型及额度。"


def packet(kind, **fields):
    return {"type":kind, **fields}


class Stream:
    """One writer, one reader. No reconnect/replay within a task."""
    def __init__(self, proc):
        self.proc = proc
        self.audio = 0
        self.items = []
        self.lock = threading.Lock()
        self.ready = threading.Event()
        self.closed = threading.Event()
        self.waiting = None
        self.out = queue.Queue(96)
        self.frames = []
        self.media = 0
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=self._write, daemon=True).start()

    def close(self):
        self.closed.set()
        self.ready.set()
        if self.proc.poll() is None:
            self.proc.kill()
        with self.lock:
            pending, self.waiting = self.waiting, None
        if pending:
            pending.put(None)
        try:
            self.out.put_nowait(None)
        except queue.Full:
            pass

    def enqueue(self, message):
        if self.closed.is_set():
            raise ValueError(FAILED)
        try:
            self.out.put_nowait(message)
        except queue.Full:
            self.close()
            raise ValueError("实时连接积压，已停止。") from None

    def _send(self, event):
        self.proc.stdin.write(json.dumps(event,ensure_ascii=False,separators=(",",":")).encode()+b"\n")
        self.proc.stdin.flush()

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
                job = self.out.get(timeout=180)
                if job is None or self.closed.is_set():
                    break
                kind, value = job
                if kind=="a":
                    self.media += 1
                    if self.media>1250:
                        break
                    buf = base64.b64decode(value,validate=True)
                    if not 0<len(buf)<=48000 or len(buf)%2:
                        break
                    self.audio += len(buf)
                    self._send(packet("input_audio_buffer.append",audio=value))
                elif kind=="v":
                    if len(self.frames)>=4:
                        old = self.frames.pop(0)
                        with self.lock:
                            self.items.remove(old)
                        self._send(packet("conversation.item.delete",item_id=old))
                    image = packet("input_image",image_url="data:image/jpeg;base64,"+value)
                    self.frames.append(self._item([image]))
                elif kind=="ask":
                    detail, image, answer = value
                    with self.lock:
                        if self.waiting or self.closed.is_set():
                            break
                        self.waiting = answer
                    if self.audio>=4800:
                        self._send(packet("input_audio_buffer.commit"))
                        self.audio = 0
                    self._item([packet("input_text",text=detail), packet("input_image",image_url=image)])
                    self._send(packet("response.create", response={"output_modalities":["text"],
                                                                 "max_output_tokens":512}))
                elif kind=="end":
                    with self.lock:
                        if self.waiting:
                            break
                        items,self.items = self.items,[]
                    self._send(packet("input_audio_buffer.clear"))
                    for key in items:
                        self._send(packet("conversation.item.delete",item_id=key))
                    self.audio = self.media = 0
                    self.frames.clear()
        except (OSError, ValueError, queue.Empty):
            pass
        finally:
            self.close()
            self.proc.stdin.close()

    def _item(self, content):
        key = "as_" + uuid.uuid4().hex[:20]
        with self.lock:
            self.items.append(key)
        self._send(packet("conversation.item.create",item=dict(id=key,type="message",role="user",content=content)))
        return key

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
                    if kind=="input_audio_buffer.committed":
                        with self.lock:
                            self.items.append(data["item_id"])
                    if kind=="response.done":
                        response = data["response"]
                        if response["status"]!="completed":
                            break
                        messages = [i for i in response["output"] if i["type"]!="reasoning"]
                        if len(messages)!=1 or messages[0]["type"]!="message":
                            break
                        parts = messages[0]["content"]
                        if len(parts)!=1 or parts[0]["type"]!="output_text" or len(parts[0]["text"])>8192:
                            break
                        with self.lock:
                            if not self.waiting or self.closed.is_set():
                                break
                            self.items.append(messages[0]["id"])
                            self.waiting.put(parts[0]["text"])
                            self.waiting = None
        except (ValueError, KeyError, TypeError, OSError):
            pass
        finally:
            self.close()
            self.proc.wait()

    def decide(self, detail, image):
        response = queue.Queue()
        self.enqueue(("ask",(detail,image,response)))
        try:
            answer = response.get(timeout=25)
        except queue.Empty:
            self.close()
            answer = None
        if not answer or self.closed.is_set():
            raise ValueError(FAILED)
        return answer


class Realtime(LocalModel):
    kind = "realtime"

    def __init__(self):
        super().__init__(None, "gpt-realtime-2.1")
        if sys.platform!="darwin" or not os.getenv("AIRSTEP_VISION"):
            raise ValueError("实时音画当前需要 macOS 原生应用。")
        if not os.getenv("OPENAI_API_KEY"):
            raise ValueError("需要已有 OPENAI_API_KEY，Codex 登录无法代替。")
        self.stream = None
        self.active = False

    def media(self, data):
        if data=="begin":
            if not self.stream or self.stream.closed.is_set():
                try:
                    proc = subprocess.Popen([os.environ["AIRSTEP_VISION"],"--realtime-stdio"],
                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                        env={"OPENAI_API_KEY":os.environ["OPENAI_API_KEY"]})
                    self.stream = Stream(proc)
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
                elif data.startswith("v:/9") and len(data)<=2000002:
                    if self.stream.out.qsize()<4:
                        self.stream.enqueue(("v",data[2:]))
                else:
                    self.cancel()
            except ValueError:
                self.cancel()

    def decide_desktop(self, task, instructions, detail, image):
        stream = self.stream
        if not self.active or not stream:
            raise ValueError(FAILED)
        return stream.decide(detail,image)

    def complete(self, payload):
        raise ValueError("实时音画仅接受原生语音指令。")

    def cancel(self):
        self.active = False
        if self.stream:
            self.stream.close()
            self.stream = None

    def close(self):
        self.cancel()
        super().close()
