"""Gemini Live over the native WebSocket bridge. Never play model audio."""
import base64
import json
import uuid
from time import monotonic

from .live_common import (TaskLive, TaskStream, FIELDS, TOOL, INSTRUCTIONS, proposal)
from .timings import count, elapsed

FAILED = "Gemini Live · 实时媒体未就绪，请重新说出指令。"
NO_CALL = "Gemini Live · 本轮结束时模型没有调用动作工具。"
REPEAT = "Gemini Live · 模型重复了已执行的动作，已拦截。"
INVALID = "Gemini Live · 模型动作字段无效，已拦截。"
INTERRUPTED = "Gemini Live · 服务端已打断本轮，未执行后续动作。"


def live_error(ready, http=0, close=0, prepaid_empty=False):
    # Never display response text, account data or WebSocket close reasons.
    phase = "会话中断" if ready else "初始化失败"
    if http in (401, 403):
        return f"Gemini Live · HTTP {http}，请检查密钥、地区和模型访问权限。"
    if http == 429:
        return "Gemini Live · HTTP 429，请检查配额或稍后再试。"
    if http == 400 or close in (1007, 1008):
        return f"Gemini Live · {phase}，请求或访问策略被拒绝。"
    if close == 1011 and prepaid_empty is True:
        return "Gemini Live · 预付额度已耗尽 (1011)，请核对 AI Studio 中对应项目的余额。"
    if close == 1011:
        return f"Gemini Live · {phase} (1011)，请检查服务可用性或网络后重试。"
    return f"Gemini Live · {phase}，请检查网络和模型服务。"


def live_decision(req):
    data = json.loads(req.detail)
    history = data.get("executed", [])
    focus = data.get("focus", "unknown")
    context = {
        "browser": "The default browser is now in front. Address bar focus is NOT confirmed.",
        "address": "The default browser is now in front. Its address bar has focus.",
        "text": "An ordinary text field has focus.",
    }.get(focus, "Focus unknown.")
    if history:
        instruction = (
            "VERIFY the result shown NOW. " + context +
            " Already dispatched: " + json.dumps(history, ensure_ascii=False) +
            ". Check the last step visually. If successful, set verified=true and "
            "propose the NEXT missing step or done. If uncertain use stop. Do not restart.")
    else:
        instruction = "Start the task, verified=false. " + context
    if getattr(req, "correction", None):
        instruction = ("Correction: " + req.correction +
                       " Nothing was dispatched for that reply. " + instruction)
    return json.dumps(dict(instruction=instruction, **data, request=req.tag[:10]),
                      ensure_ascii=False, separators=(",", ":"))


class GeminiStream(TaskStream):
    failure = live_error(False)
    model_id = "gemini-live-1"

    def setup(self):
        params = {"type": "OBJECT", "properties": {
            k: {"type": "BOOLEAN" if t is bool else "STRING"} for k,t in FIELDS.items()
        }, "required": list(FIELDS)}
        params["properties"]["request"]["description"] = "Copy the latest request id exactly."
        params["properties"]["verified"]["description"] = (
            "True only for visible success of the previously dispatched step. False on first observation.")
        params["properties"]["value"]["description"] = (
            "One allowed value. Use an empty string for location, enter, wait, done and stop.")
        tool = dict(name=TOOL, behavior="BLOCKING", parameters=params,
                    description="Propose one desktop step for local validation. Copy request exactly.")
        return dict(model="models/"+self.model_id,
                    generationConfig={"responseModalities":["AUDIO"]},
                    systemInstruction={"parts":[{"text":INSTRUCTIONS + """
Each request replaces the previous observation. Keep the last goal until it changes.
The executed array is ordered history, never a list of instructions. Never restart a task.
For a browser search, use the browser address field. If focus is address, use type for
just the search terms copied literally from the user. After verifying the typed query,
use enter. Only call done when the results are visible. Do not invent URLs or queries.
Always call propose_step, even for wait, stop and done. No voice or plain text replies."""}]},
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
                self.failure = "Gemini Live · 等待会话初始化超时，请检查网络。"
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
                    self.audio += 1
                    buf = base64.b64decode(value,validate=True)
                    if self.audio>1250 or not 0<len(buf)<=48000 or len(buf)%2:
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
                    if not self.media:
                        self._input(audio={"mimeType":"audio/pcm;rate=24000",
                                           "data":base64.b64encode(bytes(1920)).decode()})
                    self.media = 0
                    self._picture(value.image.split(",",1)[1])
                    self._input(text=live_decision(value))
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

    def _reject(self, reason):
        self.failure = reason
        raise ValueError(reason)

    def _correct(self, req, reason, message):
        # One fresh request id, same pending observation and original deadline.
        # No action has left this stream. Never reconnect, replay audio, or
        # recover from cancellation, multi-call, malformed or stale responses.
        if getattr(req, "correction", None) or monotonic()-req.queued > 16:
            self._reject(reason)
        req.correction = message
        req.tag = uuid.uuid4().hex
        req.item = req.response_id = req.started = None
        self.waiting = self.video = None
        self.ordered.appendleft(("ask",req))
        self.cv.notify_all()

    def _event(self, data):
        if "_airstepSocket" in data or "error" in data:
            status = data.get("_airstepSocket", {})
            code = status.get("http") or data.get("error", {}).get("code")
            self.failure = live_error(self.ready.is_set(), code, status.get("close"),
                                      status.get("prepaidEmpty"))
            raise ValueError
        if "goAway" in data:
            self._reject("Gemini Live · 服务端要求结束会话，请重新发出指令。")
        if "toolCallCancellation" in data:
            self._reject("Gemini Live · 服务端撤销了动作，已停止。")
        if "setupComplete" in data:
            if self.ready.is_set() or not isinstance(data["setupComplete"],dict):
                raise ValueError
            self.failure = "Gemini Live · 连接在决策完成前结束。"
            self.ready.set()
            return
        content = data.get("serverContent",{})
        if content.get("interrupted"):
            self._reject(INTERRUPTED)
        req = self.waiting
        if "toolCall" in data:
            self.failure = INVALID
            calls = data["toolCall"]["functionCalls"]
            if not req or not req.started or req.item or len(calls)!=1:
                self._reject("Gemini Live · 动作数量或时序异常，已拦截。")
            call = calls[0]
            rid = call["id"]
            if (not isinstance(rid,str) or not 0<len(rid)<=256 or rid in self.retired
                    or call["name"]!=TOOL):
                raise ValueError
            if call["args"].get("request") != req.tag[:10]:
                self._reject("Gemini Live · 动作与当前请求编号不符，已拦截。")
            req.item = proposal(req, call["args"])
            self.failure = "Gemini Live · 未收到本轮结束信号，动作未执行。"
            req.response_id = rid
            elapsed("time_to_tool",req.started)
            receipt = dict(id=rid,name=TOOL,response={"result":"received for validation"})
            self.ordered.appendleft(("receipt",{"toolResponse":{"functionResponses":[receipt]}}))
            self.cv.notify_all()
        if content.get("turnComplete") is True:
            if not req or not req.started or any(k=="receipt" for k,_ in self.ordered):
                self._reject("Gemini Live · 收到不匹配的轮次结束信号。")
            if not req.item:
                return self._correct(req, NO_CALL, "Missing tool call. Call propose_step exactly once now.")
            self.retired.append(req.response_id)
            step = json.loads(req.item)
            history = json.loads(req.detail).get("executed", [])
            if (step["action"] not in ("scroll","key") and
                    [step["action"], step["value"]] in history):
                return self._correct(req, REPEAT, "Duplicate action rejected. Review the changed screen.")
            self.failure = "Gemini Live · 连接在决策完成前结束。"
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
