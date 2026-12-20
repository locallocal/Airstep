"""One local worker per task. Recheck user takeover while awaiting each reply."""
import queue
import subprocess
import threading
import time


class InputWorker:
    def __init__(self, args):
        self.proc = subprocess.Popen(
            args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.replies = queue.Queue()
        self.reader = threading.Thread(target=self._reader, daemon=True)
        self.reader.start()

    def _reader(self):
        try:
            for line in self.proc.stdout:
                self.replies.put(line.strip().decode("ascii", "replace"))
        finally:
            self.replies.put("failed")

    def _request(self, line, guard):
        if line:
            guard()
            self.proc.stdin.write((line+"\n").encode("ascii"))
            self.proc.stdin.flush()
        end = time.monotonic() + (1 if line else 6)
        while time.monotonic()<end:
            guard()
            try:
                result = self.replies.get(timeout=.012)
            except queue.Empty:
                continue
            if result=="failed":
                raise ValueError("桌面服务无法核对窗口、控件或画面，已停止。")
            guard()
            return result
        raise ValueError("桌面服务响应超时，未重试。")

    def close(self):
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait()
        self.proc.stdin.close()
        self.reader.join()
        self.proc.stdout.close()
