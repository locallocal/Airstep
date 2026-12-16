"""Local browser fixture for a prebuilt macOS OCR worker. No driver or model."""
from airstep.desktop_pipe import serve
from airstep.server import Server

with Server(tray=True) as app:
    print(f"http://{app.host}/#{app.secret}", flush=True)
    serve(app, web=True)
