"""Native helpers receive no URL, session token, screen data or credentials."""
import platform
import subprocess
import sys
import threading
import webbrowser
from pathlib import Path

NATIVE = Path(__file__).parent / "native"


def command(system):
    if system == "Darwin":
        helper = NATIVE / "AirstepTray.app/Contents/MacOS/AirstepTray"
        return [str(helper)] if helper.exists() else ["/usr/bin/swift", str(NATIVE / "Tray.swift")]
    if system == "Windows":
        script = (NATIVE / "tray.ps1").read_text(encoding="utf-8")
        return ["powershell.exe", "-NoProfile", "-NonInteractive", "-STA", "-Command", script]
    if system == "Linux":
        return [sys.executable, str(NATIVE / "tray_linux.py")]
    raise ValueError("当前系统没有托盘适配器。")


def handle(app, url, action):
    if action == "open":
        webbrowser.open(url)
    elif action in {"stop", "quit"}:
        app.session.stop(clear=action == "quit")
        app.stop_id += 1
    return action != "quit"


def serve(app, url):
    worker = threading.Thread(target=app.serve_forever, daemon=True)
    worker.start()
    helper = None
    try:
        helper = subprocess.Popen(command(platform.system()), stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True, encoding="utf-8")
        for line in helper.stdout:
            action = line.strip()
            if not handle(app, url, action):
                break
        else:
            print("托盘不可用或意外退出，已停止本机会话。请去掉 --tray 重试。", file=sys.stderr)
    finally:
        app.session.stop(clear=True)
        app.shutdown()
        worker.join()
        if helper:
            helper.stdin.close()
            if helper.poll() is None:
                helper.terminate()
            helper.wait(timeout=5)
            helper.stdout.close()
