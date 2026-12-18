"""Continuous 16 kHz inputs. Only a correlated tool proposal can reach Computer."""
import base64
import json
import threading
from time import monotonic

from .live_common import TaskLive, TaskStream, FIELDS, TOOL, TOOL_POLICY, decision_text, proposal
from .timings import elapsed

OBSERVE = "get_observation"
PROMPT = TOOL_POLICY + """
Do not speak. Immediately call get_observation once at the start of a spoken
task. Wait for its result with the explicit goal and request token. Use the last
screen frame. Then call propose_step once with that token. Wait for its result
before doing anything else. Each new result supplies the next request and the
actual executed steps. A tool call alone does not indicate execution."""
TOOLS = [
    dict(type="function",name=OBSERVE,description="Get the first authorized desktop observation.",
         parameters={"type":"object","properties":{}}),
    dict(type="function",name=TOOL,description="Propose one step and wait for a new observation.",
         parameters={"type":"object","properties":{
             k:{"type":"boolean" if t is bool else "string"} for k,t in FIELDS.items()
         },"required":list(FIELDS)})
]


class DuplexStream(TaskStream):
    interval = .1
    video_interval = 1
    failure = "Gemini Live Duplex 未返回有效工具调用，已停止。请检查密钥与模型权限。"
    call = None
    first_call = True
    ending = False
    terminal = {"event_type":"interaction.complete"}

    def finish_task(self):
        # Stop accepting observations immediately. Allow one bounded, media-free
        # final exchange to end a duration-billed session without blocking UI.
        with self.cv:
            if self.closed.is_set() or self.waiting or not self.ready.is_set():
                self.close()
                return
            self.ending = True
            self.ordered.clear()
            self.video = None
            self.cv.notify_all()
        timer = threading.Timer(1,self.close)
        timer.daemon = True
        timer.start()

    def setup(self):
        return dict(event_type="interaction.create",model="gemini-live-duplex-1",store=False,
                    system_instruction=PROMPT,tools=TOOLS,generation_config={"thinking_level":"low"})

    def sound(self, audio):
        return dict(event_type="input.audio.append",data=audio)

    def picture(self, image):
        return dict(event_type="input.video.append",mime_type="image/jpeg",data=image)

    def result(self, name, rid, detail):
        return dict(event_type="function_result",name=name,call_id=rid,is_error=False,result=detail)

    def _event(self, event):
        kind = event["event_type"]
        if kind=="interaction.created":
            self.ready.set()
        elif kind in ("error","interaction.completed","interaction.requires_reconnection",
                      "interaction.failed","interaction.cancelled","output.interrupted","function_call.cancelled"):
            raise ValueError
        elif kind=="function_call":
            self._tool(event["name"],event["call_id"],event.get("arguments",{}))

    def _tool(self, name, rid, args):
        if (not self.ready.is_set() or self.call or not isinstance(rid,str)
                or not 0<len(rid)<=256 or rid in self.retired):
            raise ValueError
        if self.first_call:
            if name!=OBSERVE or args!={}:
                raise ValueError
            self.first_call = False
        else:
            req = self.waiting
            if name!=TOOL or not req or not req.started:
                raise ValueError
            answer = proposal(req,args)
            elapsed("time_to_tool",req.started)
            self.waiting = None
            req.reply.put(answer)
        # A call is answered only after the desktop supplies a new observation.
        # Never feed speculative success or arbitrary tool output back to the model.
        self.call = name,rid
        self.retired.append(rid)
        self.cv.notify_all()

    def _write(self):
        try:
            self._send(self.setup())
            if not self.ready.wait(12):
                return
            buf = bytearray()
            size = round(32000*self.interval)
            since = tick = monotonic()
            background_at = tick+1
            while not self.closed.is_set() and monotonic()-since<100:
                image = reply = audio = None
                with self.cv:
                    if self.ending:
                        break
                    now = monotonic()
                    while self.ordered:
                        kind, value = self.ordered.popleft()
                        if kind=="a":
                            chunk = base64.b64decode(value,validate=True)
                            if not 0<len(chunk)<=32000 or len(chunk)%2 or len(buf)>96000:
                                return
                            buf.extend(chunk)
                        elif kind=="ask" and self.waiting is None:
                            self.waiting = value
                        else:
                            return
                    if now>=tick:
                        audio = base64.b64encode(buf[:size].ljust(size,b"\0")).decode()
                        del buf[:size]
                        tick = now+self.interval
                    req = self.waiting
                    if req and not req.started and self.call and now>=self.next_video:
                        image = req.image.split(",",1)[1]
                        reply = self.result(*self.call,json.loads(decision_text(req)))
                        self.call = None
                    elif not req and self.video and now>=max(background_at,self.next_video):
                        queued,stamp,jpeg = self.video
                        self.video = None
                        if now-queued<=.45 and (not stamp or stamp>self.authority):
                            image = jpeg
                    if not audio and not image:
                        self.cv.wait(timeout=max(0,tick-now))
                        continue
                if self.ending:
                    break
                if audio:
                    self._send(self.sound(audio))
                if image:
                    self._send(self.picture(image))
                    self.next_video = monotonic()+self.video_interval
                if reply:
                    req.started = monotonic()
                    self._send(reply)
            if self.ending and not self.closed.is_set():
                self._send(self.terminal)
                self.closed.wait(1)
        except (OSError, ValueError, TypeError, IndexError):
            pass
        finally:
            self.close()
            self.proc.stdin.close()


class SeedStream(DuplexStream):
    terminal = {"type":"session.close"}
    interval = .02
    video_interval = .5
    failure = "豆包实时音视频未返回有效工具调用，已停止。请检查密钥与服务权限。"

    def setup(self):
        audio = {"input":{"format":{"type":"pcm","rate":16000}},
                 "output":{"format":{"type":"pcm_s16le","rate":24000},"voice":"zh_female_vv_jupiter_bigtts"}}
        return dict(type="session.create",session=dict(model="1.3.0.0",audio=audio,
                    instructions=PROMPT,tools=TOOLS),extension={"video":{"frame_format":"JPEG","frame_rate":2}})

    def sound(self, audio):
        return dict(type="input_audio_buffer.append",audio=audio)

    def picture(self, image):
        return dict(type="input_image_buffer.append",image=image)

    def result(self, name, rid, detail):
        part = dict(type="input_text",text=json.dumps(detail,ensure_ascii=False))
        return dict(type="conversation.item.create",items=[dict(role="tool",call_id=rid,content=[part])])

    def _event(self, event):
        kind = event["type"]
        if kind=="session.created":
            self.ready.set()
        elif kind in ("error","session.closed","response.canceled","response.cancelled"):
            raise ValueError
        elif kind=="response.function_call_arguments.done":
            call, = event["items"]
            self._tool(call["name"],call["call_id"],json.loads(call["arguments"]))


class GeminiDuplex(TaskLive):
    kind, model_id = "gemini-duplex","gemini-live-duplex-1"
    helper, key_env, provider = "--gemini-duplex-stdio","GEMINI_API_KEY","Gemini"
    stream_class, failure = DuplexStream,DuplexStream.failure


class Doubao(TaskLive):
    kind, model_id = "doubao-live","Doubao-Seed-Realtime-1.0"
    helper, key_env, provider = "--doubao-live-stdio","DOUBAO_API_KEY","豆包"
    stream_class, failure = SeedStream,SeedStream.failure
