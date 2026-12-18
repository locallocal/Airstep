"""Gemini Live over the native WebSocket bridge. Never play model audio."""
import base64
import json
from time import monotonic

from .live_common import (TaskLive, TaskStream, FIELDS, TOOL, INSTRUCTIONS, decision_text, proposal)
from .timings import count, elapsed

FAILED = "Gemini Live 未返回有效决策，已停止。请检查密钥、模型权限及网络。"
class GeminiStream(TaskStream):
    failure = FAILED
    model_id = "gemini-live-1"

    def setup(self):
        params = {"type": "OBJECT", "properties": {
            k: {"type": "BOOLEAN" if t is bool else "STRING"} for k,t in FIELDS.items()
        }, "required": list(FIELDS)}
        tool = dict(name=TOOL, behavior="BLOCKING", parameters=params,
                    description="Propose one desktop step for local validation. Copy request exactly.")
        return dict(model="models/"+self.model_id,
                    generationConfig={"responseModalities":["AUDIO"]},
                    systemInstruction={"parts":[{"text":INSTRUCTIONS}]},
                    tools=[{"functionDeclarations":[tool]}],
                    realtimeInputConfig={"automaticActivityDetection":{"disabled":True}})

    def _input(self, **parts):
        self._send({"realtimeInput":parts})

    def _picture(self, image):
        self._input(video={"mimeType":"image/jpeg","data":image})
        self.has_video = True
        self.next_video = monotonic()+1
        count("video_sent")

    def _write(self):
        try:
            self.has_video = False
            self.next_video = monotonic()+1  # reserve the first frame for the goal
            self._send({"setup":self.setup()})
            if not self.ready.wait(12):
                return
            active = False
            while not self.closed.is_set():
                job = self._next()
                if not job:
                    break
                kind, value = job
                if kind=="receipt":
                    self._send(value)
                    continue
                if not active:
                    self._input(activityStart={})
                    active = True
                if kind=="a":
                    self.media += 1
                    buf = base64.b64decode(value,validate=True)
                    if self.media>1250 or not 0<len(buf)<=48000 or len(buf)%2:
                        break
                    self._input(audio={"mimeType":"audio/pcm;rate=24000","data":value})
                elif kind=="v":
                    queued,stamp,image = value
                    if monotonic()-queued>.45 or (stamp and stamp<=self.authority):
                        count("video_expired")
                        continue
                    self._picture(image)
                elif kind=="ask":
                    if self.has_video and self.closed.wait(max(0,self.next_video-monotonic())):
                        return
                    elapsed("decision_queue",value.queued)
                    self._picture(value.image.split(",",1)[1])
                    self._input(text=decision_text(value))
                    value.started = monotonic()
                    self._input(activityEnd={})
                    active = False
                else:
                    break
        except (OSError, ValueError, IndexError, TypeError):
            pass
        finally:
            self.close()
            self.proc.stdin.close()

    def _event(self, data):
        if any(k in data for k in ("error","goAway","toolCallCancellation")):
            raise ValueError
        if "setupComplete" in data:
            if self.ready.is_set() or not isinstance(data["setupComplete"],dict):
                raise ValueError
            self.ready.set()
            return
        content = data.get("serverContent",{})
        if content.get("interrupted"):
            raise ValueError
        req = self.waiting
        if "toolCall" in data:
            calls = data["toolCall"]["functionCalls"]
            if not req or not req.started or req.item or len(calls)!=1:
                raise ValueError
            call = calls[0]
            rid = call["id"]
            if (not isinstance(rid,str) or not 0<len(rid)<=256 or rid in self.retired
                    or call["name"]!=TOOL):
                raise ValueError
            req.item = proposal(req, call["args"])
            req.response_id = rid
            elapsed("time_to_tool",req.started)
            receipt = dict(id=rid,name=TOOL,response={"result":"received for validation"})
            self.ordered.appendleft(("receipt",{"toolResponse":{"functionResponses":[receipt]}}))
            self.cv.notify_all()
        if content.get("turnComplete") is True:
            if not req or not req.item or any(k=="receipt" for k,_ in self.ordered):
                raise ValueError
            self.retired.append(req.response_id)
            self.waiting = None
            req.reply.put(req.item)
            self.cv.notify_all()

class GeminiLive(TaskLive):
    kind = "gemini-live"
    model_id = GeminiStream.model_id
    provider = "Gemini"
    key_env = "GEMINI_API_KEY"
    helper = "--gemini-live-stdio"
    failure = FAILED

    stream_class = GeminiStream
