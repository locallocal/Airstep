import json
import secrets
import re
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from .desktop import capabilities, drive
from .connections import choices, connect, CommandModel
from .providers import LocalModel, transcribe
from .session import Session

WEB = Path(__file__).parent / "web"
FILES = {"/preferences": ("index.html", "text/html"), "/": ("index.html", "text/html"), "/app.js": ("app.js", "text/javascript"),
         "/screen.js": ("screen.js", "text/javascript"),
         "/style.css": ("style.css", "text/css")}


def endpoint(port, name):
    if port is None and name in (None, ""):
        return None
    if (type(port) is not int or not 1 <= port <= 65535 or not isinstance(name, str)
            or not re.fullmatch(r"[a-zA-Z0-9_.:/@+-]{1,128}", name)):
        raise ValueError("请填写有效端口和模型名，或同时留空。")
    return port, name


class Server(ThreadingHTTPServer):
    def __init__(self, port=0, model=None, stt=None, enable_drive=False, auto=False, tray=False, *, native=False):
        super().__init__(("127.0.0.1", port), Handler, bind_and_activate=not native)
        if native:
            self.server_port = 0
        self.host = f"127.0.0.1:{self.server_port}"
        self.secret = secrets.token_urlsafe(32)
        self.stt = stt
        self.session = Session(model, drive if enable_drive else None, auto)
        self.stop_id = 0
        self.desktop_pipe = None
        self.info = {"profile": 0, "providers": choices(), "provider": getattr(model, "kind", "local"),
                     "images": getattr(model, "images", bool(model)), "modelPort": getattr(model, "port", None),
                     "sttPort": stt[0] if stt else None, "sttName": stt[1] if stt else None,
                     **capabilities(), "model": getattr(model, "selected", model.name) if model else None,
                     "stt": bool(stt), "drive": enable_drive, "auto": auto, "tray": tray}

    def server_close(self):
        if isinstance(getattr(getattr(self, "session", None), "model", None), LocalModel):
            self.session.model.close()
        super().server_close()

    def configure(self, data, profile, *, native_audio=False, credential=None, preflight=False):
        if self.info["drive"]:
            raise ValueError("真实输入模式下不能切换服务。")
        fields = {"modelPort", "model", "sttPort", "sttName"}
        if set(data) not in (fields, fields | {"provider", "images", "consent"}):
            raise ValueError("服务设置不完整。")
        kind = data.get("provider", "local")
        live = ("realtime","openai-live","gemini-live","gemini-duplex","qwen-live","doubao-live","minicpm-live","minicpm-video")
        if (credential or preflight) and kind not in ("openai","realtime","openai-live","gemini-live","gemini-duplex","qwen-live","doubao-live","anthropic","gemini","qwen","openrouter","custom"):
            raise ValueError("所选服务不接收 API Key。")
        if kind == "local":
            planner = endpoint(data["modelPort"], data["model"])
            model = LocalModel(*planner) if planner else None
        else:
            if data.get("consent") is not True or (kind not in ("minicpm-live","minicpm-video") and data["modelPort"] is not None):
                raise ValueError("请先确认模型服务及数据去向。")
            planner = None
            if kind in live:
                if not native_audio or data["images"] is not True:
                    raise ValueError("实时服务需要另行允许原始语音和画面。")
                from .live_models import live_model
                model = live_model(kind, data["model"], data["modelPort"], credential, preflight)
                data["model"] = model.name
            else:
                model = connect(kind, data["model"], data["images"], credential=credential, preflight=preflight)
        speech = endpoint(data["sttPort"], data["sttName"])
        if any(pair and pair[0] == self.server_port for pair in (planner, speech)):
            raise ValueError("服务不能指向 Airstep 自身。")
        with self.session.lock:
            self.check_profile(profile)
            if preflight:
                if kind=="qwen-live":
                    import hashlib
                    return hashlib.sha256(model.scope.encode()).hexdigest()
                if kind=="custom":
                    import hashlib
                    return hashlib.sha256((model.host.lower()+model.prefix).encode()).hexdigest()
                return ""
            if isinstance(self.session.model, CommandModel):
                self.session.model.cancel()
            if isinstance(self.session.model, LocalModel):
                self.session.model.close()
            if self.session.active:
                self.session.active.set()
            self.session.model = model
            self.session.generation += 1
            self.session.history.clear()
            self.session.digest = self.session.last_scroll = self.session.pending = None
            self.stt = speech
            self.info = dict(self.info, **{k:data[k] for k in fields}, provider=kind,
                             images=bool(model and model.images), stt=bool(speech),
                             profile=self.info["profile"]+1)
        if self.desktop_pipe:
            self.desktop_pipe.profile_changed()
        return dict(self.info, stopId=self.stop_id)

    def check_profile(self, value):
        if value != str(self.info["profile"]):
            raise ValueError("本机服务配置已变更，请刷新面板。")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(10)

    def send(self, data, status=200, mime="application/json"):
        if isinstance(data, dict):
            data = json.dumps(data, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'self'; object-src 'none'; "
                         "base-uri 'none'; frame-ancestors 'none'; img-src 'self' data:; media-src 'self' blob:")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.headers.get("Host") != self.server.host or self.path not in FILES:
            return self.send({}, 404)
        path, mime = FILES[self.path]
        self.send((WEB / path).read_bytes(), mime=mime)

    def do_POST(self):
        app = self.server
        if (self.headers.get("Host") != app.host
                or self.headers.get("Origin") != "http://" + app.host
                or not secrets.compare_digest(self.headers.get("X-Airstep", "").encode(),
                                              app.secret.encode())):
            return self.send({"error": "会话无效，请重新打开终端中的链接。"}, 403)
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size <= 2_000_000:
                raise ValueError("请求过大或为空。")
            data = self.rfile.read(size)
            profile = self.headers.get("X-Airstep-Profile", "0")
            if self.path == "/transcribe":
                with app.session.lock:
                    app.check_profile(profile)
                    speech = app.stt
                if not speech:
                    raise ValueError("未设置转写服务。")
                result = {"text": transcribe(*speech, data, self.headers.get_content_type())}
            else:
                body = json.loads(data)
                if not isinstance(body, dict):
                    raise ValueError("请求格式错误。")
                if self.path == "/info":
                    result = dict(app.info, stopId=app.stop_id)
                elif self.path == "/settings":
                    result = app.configure(body, profile)
                elif self.path == "/control":
                    result = {"stopId": app.stop_id}
                elif self.path == "/progress":
                    result = app.session.progress(body.get("ticket"), body.get("request"), body.get("frame"))
                elif self.path == "/ask":
                    with app.session.lock:
                        app.check_profile(profile)
                        expected = app.session.generation
                    result = app.session.ask(body.get("text"), body.get("frame"),
                                             expected_generation=expected)
                elif self.path == "/confirm":
                    result = app.session.confirm(body.get("ticket"))
                elif self.path == "/stop":
                    clear = body.get("clear") is True
                    if app.desktop_pipe:
                        result = app.desktop_pipe.interrupt(clear, notify_panel=False)
                    else:
                        result = app.session.stop(clear)
                else:
                    return self.send({}, 404)
        except (UnicodeError, json.JSONDecodeError, RecursionError):
            return self.send({"error": "请求格式错误。"}, 400)
        except ValueError as exc:
            return self.send({"error": str(exc)}, 400)
        self.send(result)
