"""Private, local stdio transport for the Rust desktop. No server ticket on stdout."""
import json
import os
import sys
import threading
import webbrowser

from .computer import Computer, NO_MODEL
from .planning import STOP, normalize


class DesktopPipe:
    def __init__(self, server, output):
        self.server = server
        self.output = output
        self.guard = threading.Lock()
        self.number = 0
        self.pending = None
        self.busy = False
        self.closed = False
        self.turn = None

    def _send(self, kind, text=""):
        # Bind each reply to a request. Untrusted replies may never add protocol lines.
        line = " ".join(text.replace("\t", " ").splitlines())[:4096]
        try:
            print(kind, self.number, line, sep="\t", file=self.output, flush=True)
        except (BrokenPipeError, OSError):
            self.closed = True
            self.server.session.stop(clear=True)

    def profile_changed(self):
        with self.guard:
            self.turn = self.pending = None
            self.busy = False
            self._send("service", self.profile())

    def interrupt(self, clear=False, notify_panel=True):
        with self.guard:
            self.turn = self.pending = None
            self.busy = False
            result = self.server.session.stop(clear)
            if notify_panel:
                self.server.stop_id += 1
            self._send("stopped", "" if notify_panel else "web")
            return result

    def profile(self):
        return str(self.server.info["profile"]) + ":" + self.server.info["provider"] + ("+vision" if self.server.info["images"] else "")

    def _computer(self, number, mode, packet, generation):
        session = self.server.session
        turn = None
        try:
            profile, sep, packet = packet.partition(":")
            with session.lock:
                if not sep or profile != str(self.server.info["profile"]):
                    raise ValueError("服务设置已变化，请重试。")
                if session.generation != generation or session.active or session.pending:
                    raise ValueError("请求已停止或已有操作正在执行。")
                model = session.model
                if not model or not model.images:
                    raise ValueError(NO_MODEL)
            if mode == "observe":
                data = json.loads(packet)
                if data["goal"]:
                    turn = Computer(model, data["goal"], "Darwin")
                else:
                    with self.guard:
                        turn = self.turn if number == self.number else None
                    if turn is None or turn.model is not model:
                        raise ValueError("该操作已取消。")
                result = turn.decide(data["jpeg"], data.get("focus","unknown"))
            else:
                from .portable import execute
                result = execute(session, model, packet, generation)
        except ValueError as exc:
            result = {"reply": str(exc)}
        except Exception:
            result = {"reply": "画面或模型处理失败，已停止。"}
        with self.guard:
            if self.closed or number != self.number or not self.busy:
                return
            self.busy = False
            self.turn = turn if "step" in result else None
            if self.turn:
                self._send("step", result["step"])
            else:
                self._send("result", result["reply"])

    def _work(self, number, operation):
        try:
            result = operation()
            steps = result.get("steps", [])
            text = result.get("summary") or result["reply"]
            if steps:
                text += "  " + " → ".join(steps)
            ticket = result.get("ticket")
        except ValueError as error:
            ticket, text = None, str(error)
        except Exception:
            ticket, text = None, "本机助手发生错误，已取消。"
        with self.guard:
            if self.closed or number != self.number or not self.busy:
                return
            self.busy = False
            self.pending = ticket
            self._send("approval" if ticket else "result", text)

    def dispatch(self, line):
        if line in ("quit", "stop"):
            self.interrupt(clear=line == "quit")
            return line != "quit"
        if line == "panel":
            url = f"http://{self.server.host}/preferences#{self.server.secret}"
            threading.Thread(target=webbrowser.open, args=(url,), daemon=True).start()
            return True
        fields = line.split("\t", 2)
        with self.guard:
            if self.closed:
                return False
            if self.busy or len(fields) < 2 or not fields[1].isascii() or not fields[1].isdigit():
                return False
            number = int(fields[1])
            if number <= self.number:
                return False
            session = self.server.session
            if fields[0] in ("observe", "computer") and len(fields) == 3:
                self.number = number
                self.busy = True
                self.pending = None
                threading.Thread(target=self._computer, args=(number, fields[0], fields[2], session.generation),
                                 daemon=True).start()
                return True
            if fields[0] == "ask" and len(fields) == 3:
                if normalize(fields[2]) in STOP:
                    self.number = number
                    self.pending = None
                    session.stop()
                    self.server.stop_id += 1
                    self._send("stopped")
                    return True
                generation = session.generation
                def operation():
                    return session.ask(fields[2], expected_generation=generation)
            elif fields[0] == "confirm" and len(fields) == 2:
                # A web stop may have landed between the native click and this read.
                if not self.pending:
                    self.number = number
                    self._send("result", "操作未授权或确认已过期。")
                    return True
                ticket = self.pending
                def operation():
                    return session.confirm(ticket)
            else:
                return False
            self.pending = None
            self.number = number
            self.busy = True
            threading.Thread(target=self._work, args=(number, operation), daemon=True).start()
            return True


def serve(server):
    if sys.platform == "darwin" and os.environ.get("AIRSTEP_VISION"):
        from .vision import Vision
        server.session.reader = Vision(os.environ["AIRSTEP_VISION"])
        server.info["reader"] = True
    pipe = DesktopPipe(server, sys.stdout)
    server.desktop_pipe = pipe
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    try:
        mode = "auto" if server.info["auto"] else "drive" if server.info["drive"] else "preview"
        with pipe.guard:
            configured = server.info["provider"] != "local" or server.info["images"]
            pipe._send("ready", pipe.profile() if configured else mode)
        while not pipe.closed:
            line = sys.stdin.readline(2100000)
            if not line.endswith("\n") or not pipe.dispatch(line.rstrip("\r\n")):
                break
    finally:
        pipe.closed = True
        server.session.stop(clear=True)
        server.shutdown()
        worker.join()
