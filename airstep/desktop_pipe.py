"""Private, local stdio transport for the Rust desktop. No server ticket on stdout."""
import json
import os
import sys
import threading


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

    def interrupt(self, clear=False, notify_panel=True, number=None):
        with self.guard:
            if number is not None:
                # A stop may have overtaken an unsent observation in the native queue.
                self.number = max(self.number,number)
            self.turn = self.pending = None
            self.busy = False
            result = self.server.session.stop(clear)
            if notify_panel:
                self.server.stop_id += 1
            self._send("stopped", "" if notify_panel else "web")
            return result

    def profile(self):
        return str(self.server.info["profile"]) + ":" + self.server.info["provider"] + ("+vision" if self.server.info["images"] else "")

    def _computer(self, number, mode, packet, generation, ticket):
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
                    if "resumeSteps" in data:
                        turn.resume(data["resumeSteps"])
                else:
                    with self.guard:
                        turn = self.turn if number == self.number else None
                    if turn is None or turn.model is not model:
                        raise ValueError("该操作已取消。")
                    if "finalGoal" in data:
                        turn.finish_goal(data["finalGoal"])
                with self.guard:
                    if number!=self.number or not self.busy:
                        return
                result = turn.decide(data["jpeg"],data.get("focus","unknown"),data.get("partial",False),
                                     ticket=ticket,frame=data.get("frame",0),captured=data.get("captureTime",0),
                                     input_verified=data.get("inputVerified",False))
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
        if line.startswith("stop\t"):
            number = line[5:]
            if not number.isascii() or not number.isdigit() or len(number)>20:
                return False
            self.interrupt(number=int(number))
            return True
        if line in ("quit", "stop"):
            self.interrupt(clear=line == "quit")
            return line != "quit"
        if line == "settings":
            with self.guard:
                info = self.server.info
                values = [info.get(key) for key in ("profile","provider","model","modelPort","sttPort","sttName")]
                # LocalModel.name is often a display label for a CLI default.
                values[2] = getattr(self.server.session.model, "selected", values[2])
                self._send("settings", "|".join("" if v is None else str(v) for v in values))
            return True
        if line.startswith(("prepare\t","configure\t")):
            try:
                action, payload = line.split("\t",1)
                form, sep, credential = payload.partition("\t")
                preflight = action=="prepare"
                if (preflight and sep) or len(credential)>2048 or any(not 33<=ord(c)<=126 for c in credential):
                    raise ValueError("API Key 格式无效。")
                version, kind, name, port, stt, speech, images, consent, audio = form.split("|")
                if any(f not in ("0","1") for f in (images,consent,audio)) or len(form)>500:
                    raise ValueError
                data = dict(provider=kind, model=name, modelPort=int(port) if port else None,
                            sttPort=int(stt) if stt else None, sttName=speech,
                            images=images=="1", consent=consent=="1")
                if kind != "local" and not (data["consent"] and data["images"]):
                    raise ValueError("请确认外部服务会收到语音转写及全屏画面。")
                if kind in ("deepseek","claude"):
                    raise ValueError("原生操作需要支持图像的服务。")
                scope = self.server.configure(data, version, native_audio=audio=="1",
                                              credential=credential or None, preflight=preflight)
                with self.guard:
                    if preflight:
                        self._send("prepared", form+"|"+scope)
                    else:
                        self._send("saved", stt+"|"+speech)
            except (ValueError, OverflowError) as exc:
                with self.guard:
                    error = str(exc)
                    self._send("invalid", error if error and not error.isascii() else "请检查端口、模型及授权。")
            return True
        if line.startswith("media\t"):
            if line.count("\t")!=2:
                return False
            _, version, payload = line.split("\t",2)
            model = self.server.session.model
            if version==str(self.server.info["profile"]):
                if payload=="warm" and getattr(model,"kind","")=="codex" and model.images:
                    model.warm()
                elif hasattr(type(model), "media"):
                    model.media(payload)
            return True
        fields = line.split("\t", 2)
        if fields[0]=="revise" and len(fields)==2 and fields[1].isascii() and fields[1].isdigit():
            with self.guard:
                if self.closed or int(fields[1])<=self.number:
                    return False
                self.number = int(fields[1])
                self.turn = self.pending = None
                was_busy,self.busy = self.busy,False
                model=self.server.session.model
                if was_busy and hasattr(type(model),"supersede"):
                    model.supersede()
            return True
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
                ticket = session.model.stamp() if hasattr(type(session.model),"stamp") else None
                threading.Thread(target=self._computer, args=(number, fields[0], fields[2], session.generation,ticket),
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


def serve(server, *, web=False):
    if sys.platform == "darwin" and os.environ.get("AIRSTEP_VISION"):
        from .vision import Vision
        server.session.reader = Vision(os.environ["AIRSTEP_VISION"])
        server.info["reader"] = True
    pipe = DesktopPipe(server, sys.stdout)
    server.desktop_pipe = pipe
    if web:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
    else:
        # Native settings use the private inherited pipe exclusively.
        server.socket.close()
    try:
        mode = "auto" if server.info["auto"] else "drive" if server.info["drive"] else "preview"
        with pipe.guard:
            configured = server.info["provider"] != "local" or server.info["images"]
            pipe._send("ready", pipe.profile() if configured else mode)
        while not pipe.closed:
            line = sys.stdin.readline(2100000)
            if not line.endswith("\n") or not pipe.dispatch(line.rstrip("\r\n")):
                break
            del line
    finally:
        pipe.closed = True
        server.session.stop(clear=True)
        if web:
            server.shutdown()
            worker.join()
