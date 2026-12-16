"""Private, local stdio transport for the Rust desktop. No ticket or URL on stdout."""
import sys
import threading
import webbrowser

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

    def _send(self, kind, text=""):
        # Bind each reply to a request. Untrusted replies may never add protocol lines.
        line = " ".join(text.replace("\t", " ").splitlines())[:4096]
        try:
            print(kind, self.number, line, sep="\t", file=self.output, flush=True)
        except (BrokenPipeError, OSError):
            self.closed = True
            self.server.session.stop(clear=True)

    def interrupt(self, clear=False, notify_panel=True):
        with self.guard:
            self.pending = None
            self.busy = False
            result = self.server.session.stop(clear)
            if notify_panel:
                self.server.stop_id += 1
            self._send("stopped")
            return result

    def _work(self, number, operation):
        try:
            result = operation()
            steps = result.get("steps", [])
            text = result["reply"]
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
            url = f"http://{self.server.host}/#{self.server.secret}"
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
    pipe = DesktopPipe(server, sys.stdout)
    server.desktop_pipe = pipe
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    try:
        mode = "auto" if server.info["auto"] else "drive" if server.info["drive"] else "preview"
        pipe._send("ready", mode)
        while not pipe.closed:
            line = sys.stdin.readline(4200)
            if not line.endswith("\n") or not pipe.dispatch(line.rstrip("\r\n")):
                break
    finally:
        pipe.closed = True
        server.session.stop(clear=True)
        server.shutdown()
        worker.join()
