"""Shared controls for task-scoped live connections."""
import json
from .computer import SYSTEM
from .realtime import Realtime, Stream

TOOL = "propose_step"
FIELDS = {"request": str, "action": str, "value": str, "evidence": str, "verified": bool}
TOOL_POLICY = SYSTEM.replace("Return ONLY one small JSON object", "Call propose_step with request and") + """
Only decide when given a new explicit JSON request. Copy its request token exactly.
Audio is supporting context only. The last screen image is authoritative.
Call propose_step exactly once per request."""
INSTRUCTIONS = TOOL_POLICY + """
Do not speak. End the turn immediately after the receipt.
A receipt means received for validation, never executed."""


def decision_text(req):
    return json.dumps(dict(request=req.tag[:10], **json.loads(req.detail)),
                      ensure_ascii=False, separators=(",", ":"))


def proposal(req, args):
    if (not isinstance(args, dict) or args.keys() != FIELDS.keys()
            or any(type(args[k]) is not t for k, t in FIELDS.items())
            or args["request"] != req.tag[:10]):
        raise ValueError
    result = json.dumps({k:v for k,v in args.items() if k!="request"}, ensure_ascii=False)
    if len(result)>8192:
        raise ValueError
    return result


class TaskStream(Stream):
    interleave_media = False

    def finish_task(self):
        self.close()

    def _read(self):
        try:
            with self.proc.stdout as stream:
                for line in stream:
                    with self.cv:
                        self._event(json.loads(line))
        except (ValueError, KeyError, TypeError, AttributeError, IndexError, OSError):
            pass
        finally:
            self.close()
            self.proc.wait()


class TaskLive(Realtime):
    def _stream(self, proc):
        return self.stream_class(proc)

    def media(self, data):
        if data=="end":
            self.active = False
            stream,self.stream = self.stream,None
            if stream:
                stream.finish_task()
        else:
            super().media(data)

    def supersede(self):
        # There is no OpenAI response.cancel or item deletion on this socket.
        # Replace the entire session on correction. Never replay captured media.
        if self.active:
            self.cancel()
            self.media("begin")
