import json
import secrets
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from .desktop import capabilities, drive
from .providers import transcribe
from .session import Session

WEB = Path(__file__).parent / "web"
FILES = {"/": ("index.html", "text/html"), "/app.js": ("app.js", "text/javascript"),
         "/style.css": ("style.css", "text/css")}


class Server(ThreadingHTTPServer):
    def __init__(self, port=0, model=None, stt=None, enable_drive=False, auto=False, tray=False):
        super().__init__(("127.0.0.1", port), Handler)
        self.host = f"127.0.0.1:{self.server_port}"
        self.secret = secrets.token_urlsafe(32)
        self.stt = stt
        self.session = Session(model, drive if enable_drive else None, auto)
        self.stop_id = 0
        self.desktop_pipe = None
        self.info = {**capabilities(), "model": model.name if model else None,
                     "stt": bool(stt), "drive": enable_drive, "auto": auto, "tray": tray}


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
                         "base-uri 'none'; frame-ancestors 'none'; media-src 'self' blob:")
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
            if self.path == "/transcribe" and app.stt:
                result = {"text": transcribe(*app.stt, data, self.headers.get_content_type())}
            else:
                body = json.loads(data)
                if not isinstance(body, dict):
                    raise ValueError("请求格式错误。")
                if self.path == "/info":
                    result = dict(app.info, stopId=app.stop_id)
                elif self.path == "/control":
                    result = {"stopId": app.stop_id}
                elif self.path == "/progress":
                    result = app.session.progress(body.get("ticket"), body.get("request"), body.get("frame"))
                elif self.path == "/ask":
                    result = app.session.ask(body.get("text"), body.get("frame"))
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
