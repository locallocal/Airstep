"""One local app-server process. A fresh ephemeral thread per desktop task."""
import json
import queue
import re
import subprocess
import tempfile
import threading
import time
from .timings import elapsed


class CodexSession:
    def __init__(self, binary, model, env):
        self.model = model
        self.directory = tempfile.TemporaryDirectory(prefix="airstep-")
        args = [binary, "app-server", "--listen", "stdio://", "-c", 'web_search="disabled"',
                "-c", 'model_reasoning_effort="none"', "-c", "project_doc_max_bytes=0",
                "-c", "check_for_update_on_startup=false"]
        for feature in ("shell_tool", "unified_exec", "plugins", "hooks", "apps", "multi_agent",
                        "shell_snapshot", "skill_search"):
            args.extend(["--disable", feature])
        # app-server lacks exec --ignore-user-config. Disable configured MCP
        # servers before starting a thread, including servers merged by name.
        config = subprocess.run([binary, "mcp", "list", "--json", "--disable", "plugins", "--disable", "apps"], env=env, cwd=self.directory.name,
                                timeout=5, check=True, stderr=subprocess.DEVNULL, stdout=subprocess.PIPE)
        for entry in json.loads(config.stdout):
            name = entry["name"]
            if not re.fullmatch("[A-Za-z0-9_-]+", name):
                raise ValueError("Codex 工具配置无法隔离。")
            args.extend(["-c", f"mcp_servers.{name}.enabled=false"])
        self.proc = subprocess.Popen(args, cwd=self.directory.name, env=env,
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                     creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.messages = queue.Queue(256)
        self.sequence = 0
        self.thread = self.goal = None
        self.closed = threading.Event()
        self.interrupted = threading.Event()
        self.active = None
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        first_turn = None
        try:
            with self.proc.stdout as stream:
                while not self.closed.is_set():
                    line = stream.readline(4_000_001)
                    if not line or len(line)>4_000_000:
                        break
                    msg = json.loads(line)
                    if msg.get("method")=="mcpServer/startupStatus/updated" and msg["params"].get("status") in ("ready","starting"):
                        break
                    if msg.get("method")=="item/agentMessage/delta":
                        # The reader may see the first token before turn/start's
                        # reply has been consumed. Preserve ordering, not text.
                        params = msg["params"]
                        turn = (params.get("threadId"),params.get("turnId"))
                        if first_turn!=turn and params.get("delta"):
                            first_turn=turn
                            self.messages.put_nowait(dict(method="first",params=dict(
                                threadId=turn[0],turnId=turn[1],at=time.monotonic())))
                        continue
                    if "id" in msg or msg.get("method") in (
                            "turn/completed", "item/completed", "item/started"):
                        self.messages.put_nowait(msg)
        except (ValueError, OSError, queue.Full):
            pass
        finally:
            self.close()
            self.proc.wait()
            self.proc.stdin.close()
            self.directory.cleanup()

    def close(self):
        self.closed.set()
        if self.proc.poll() is None:
            self.proc.kill()
        try:
            self.messages.put_nowait(None)
        except queue.Full:
            pass

    def _next(self, *, cancel_by=None):
        try:
            limit = self.deadline if cancel_by is None else min(self.deadline,cancel_by)
            remaining = limit-time.monotonic()
            if remaining<=0:
                raise queue.Empty
            msg = self.messages.get(timeout=remaining)
        except queue.Empty:
            if cancel_by is not None:
                # No turn ID to interrupt safely. Retire this process so its
                # late reply can never be consumed by the corrected goal.
                self.close()
                raise InterruptedError from None
            raise ValueError("Codex 会话响应超时，已取消。") from None
        if msg is None or self.closed.is_set():
            raise ValueError("Codex 会话已断开，请核对 CLI 版本与登录。")
        if "method" in msg and "id" in msg:
            raise ValueError("已拒绝 Codex 的额外工具或授权请求。")
        if "error" in msg:
            raise ValueError("Codex 拒绝会话参数，请检查版本与模型。")
        return msg

    def _write(self, data):
        if self.closed.is_set():
            raise ValueError("会话已取消。")
        self.proc.stdin.write(json.dumps(data, ensure_ascii=False).encode()+b"\n")
        self.proc.stdin.flush()

    def rpc(self, method, **params):
        start = time.monotonic()
        self.sequence += 1
        status="error"
        cancel_by=None
        try:
            self._write(dict(method=method,params=params,id=self.sequence))
            while True:
                message=self._next(cancel_by=cancel_by)
                if method=="turn/start" and self.interrupted.is_set() and cancel_by is None:
                    # Give a crossing acknowledgement a short window so we can
                    # use turn/interrupt and keep the existing process warm.
                    cancel_by=time.monotonic()+.25
                if message.get("id")==self.sequence:
                    status="ok"
                    return message["result"]
        except InterruptedError:
            status="cancelled"
            raise
        finally:
            elapsed("codex_"+method.replace("/","_"),start,status)

    def interrupt(self):
        self.interrupted.set()
        try:
            self.messages.put_nowait({"method":"revise"})
        except queue.Full:
            self.close()

    def prepare(self, instructions, task=None):
        self.deadline = time.monotonic()+(25 if task else 15)
        if not self.sequence:
            self.rpc("initialize", clientInfo=dict(name="airstep", version="0.7.0"))
            self._write(dict(method="initialized", params={}))
            if not self.model:
                models = self.rpc("model/list")["data"]
                self.model = next((m["model"] for m in models if m["isDefault"]), None)
        if not self.thread or (self.goal is not None and self.goal is not task):
            if self.thread:
                self.rpc("thread/unsubscribe", threadId=self.thread)
            start = self.rpc("thread/start", model=self.model or None, sandbox="read-only",
                cwd=self.directory.name, approvalPolicy="never", ephemeral=True,
                baseInstructions="Never use tools or read files. "+instructions)
            self.thread = start["thread"]["id"]
        self.goal = task

    def decide(self, task, instructions, detail, image, valid=lambda:True, captured=0):
        self.interrupted.clear()
        setup=time.monotonic()
        self.prepare(instructions,task)
        elapsed("codex_thread_ready",setup)
        if not valid():
            raise InterruptedError
        self.first=None
        self.captured=captured
        self.started=time.monotonic()
        turn = self.rpc("turn/start", threadId=self.thread, effort="none", input=[
            {"type":"text","text":detail}, {"type":"image","url":image}])["turn"]["id"]
        self.active=turn
        cancelling=False
        answer = None
        while True:
            if not cancelling and (self.interrupted.is_set() or not valid()):
                cancelling=True
                self.deadline=min(self.deadline,time.monotonic()+3)
                self.sequence+=1
                self._write(dict(id=self.sequence,method="turn/interrupt",
                                 params=dict(threadId=self.thread,turnId=turn)))
            event = self._next()
            params = event.get("params", {})
            if params.get("threadId")!=self.thread:
                continue
            if event["method"]=="first" and params.get("turnId")==turn and not cancelling:
                self.first=params["at"]
                elapsed("ttft",self.started,end=self.first)
                if self.captured:
                    elapsed("capture_to_first_accepted_token",self.captured,end=self.first)
                continue
            if event["method"]=="turn/completed" and params["turn"]["id"]==turn:
                self.active=None
                if cancelling or not valid():
                    raise InterruptedError
                if self.first:
                    elapsed("decode",self.first)
                if params["turn"]["status"]!="completed" or not answer:
                    raise ValueError("Codex 未完成决策，请检查模型、网络和额度。")
                return answer
            if params.get("turnId")!=turn or "item" not in params:
                continue
            item = params["item"]
            if item["type"] not in ("agentMessage","userMessage","reasoning"):
                raise ValueError("已拦截非视觉决策请求。")
            if item["type"]=="agentMessage" and event["method"]=="item/completed":
                if answer is not None or len(item["text"])>8192:
                    raise ValueError("Codex 返回了多个动作或内容过长。")
                if not self.first:
                    self.first=time.monotonic()
                    elapsed("first_complete_message",self.started)
                answer = item["text"]
