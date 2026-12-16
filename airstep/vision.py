"""Read-only text finding, separate from the model, history and input executor."""
import base64
import json
import re
import subprocess
import threading

from .planning import RISK, normalize

FIND = re.compile(r"^(?:找到|查找|定位|find\s+)(.+)$", re.I)
READ = {"读屏", "读取屏幕文字", "识别文字", "read screen"}


class Vision:
    def __init__(self, executable):
        self.executable = executable
        self.slot = threading.BoundedSemaphore(1)

    def __call__(self, frame):
        if not self.slot.acquire(blocking=False):
            raise ValueError("上一次文字识别尚未结束，请稍后再试。")
        try:
            data = base64.b64decode(frame["url"].split(",", 1)[1], validate=True)
            proc = subprocess.run([self.executable, "--vision-stdin"], input=data,
                                  capture_output=True, timeout=22, check=True)
            return json.loads(proc.stdout)
        except (OSError, subprocess.SubprocessError, ValueError):
            raise ValueError("本机文字识别失败或超时，请检查共享画面。") from None
        finally:
            self.slot.release()


def guide(text, frame, reader):
    match = FIND.fullmatch(text)
    if normalize(text) not in READ and not match:
        return None
    if not frame:
        raise ValueError("请先在“语音与屏幕”中共享一个窗口。")
    if not reader:
        raise ValueError("本地文字查找需要 macOS 桌面版。")
    if len(text) > 160 or not text.isprintable() or RISK.search(text):
        raise ValueError("请使用简短、非敏感的文字查找。")
    needle = normalize(match[1]) if match else ""
    if match and not needle:
        raise ValueError("请指定要查找的文字。")
    rows = reader(frame)
    hits = [r for r in rows if needle in r["text"].lower()]
    summary = f"找到 {len(hits)} 处匹配。" if match else f"识别到 {len(hits)} 行文字。"
    if not hits:
        summary = "未识别到匹配的文字，请放大目标后重试。"
    # Never speak OCR content or feed it back as instructions.
    return {"reply": summary, "summary": summary, "source": "guide", "steps": [],
            "regions": hits[:8] if match else [], "lines": [r["text"][:180] for r in hits[:30]]}
