"""Opt-in planning adapters. Destinations and credential names are not supplied by web clients."""
import base64
import http.client
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import threading
from time import monotonic
from .timings import elapsed
from urllib.parse import urlsplit

from .providers import LocalModel, _slots

CLOUD = {
    "openai": ("OpenAI", "https://api.openai.com/v1", "OPENAI_API_KEY"),
    "anthropic": ("Anthropic", "https://api.anthropic.com/v1", "ANTHROPIC_API_KEY"),
    "gemini": ("Google Gemini", "https://generativelanguage.googleapis.com/v1beta", "GEMINI_API_KEY"),
    "deepseek": ("DeepSeek", "https://api.deepseek.com", "DEEPSEEK_API_KEY"),
    "qwen": ("通义千问 · 国际", "https://dashscope-intl.aliyuncs.com/compatible-mode/v1", "DASHSCOPE_API_KEY"),
    "openrouter": ("OpenRouter", "https://openrouter.ai/api/v1", "OPENROUTER_API_KEY"),
    "custom": ("自定义兼容服务", "", "AIRSTEP_API_KEY"),
}
CLI = {"claude": "Claude Code", "codex": "Codex CLI"}
NAME = re.compile(r"[A-Za-z0-9_][a-zA-Z0-9_.:/@+-]{0,127}")


def program(kind):
    if kind not in CLI:
        return None
    # Only direct executables. Never interpolate user requests into a shell or batch file.
    name = kind + (".exe" if os.name == "nt" else "")
    paths = os.get_exec_path() + [str(Path.home()/".local/bin"), "/opt/homebrew/bin", "/usr/local/bin"]
    for directory in paths:
        if os.path.isabs(directory):
            candidate = Path(directory)/name
            if candidate.is_file() and os.access(candidate, os.X_OK):
                return str(candidate)
    return None


def destination(kind):
    _, base, key = CLOUD[kind]
    if kind == "custom":
        base = os.environ.get("AIRSTEP_API_BASE", "")
    try:
        url = urlsplit(base)
        if url.port == 0:
            raise ValueError
    except ValueError:
        raise ValueError("请检查 HTTPS 地址和端口。") from None
    if (url.scheme != "https" or not url.hostname or url.username is not None
            or url.password is not None or url.query or url.fragment
            or not re.fullmatch(r"[a-zA-Z0-9.-]+(?::[0-9]+)?", url.netloc)
            or not re.fullmatch(r"[/a-zA-Z0-9_.~-]*", url.path) or ".." in url.path):
        raise ValueError("需要在启动环境中指定受信的 HTTPS AIRSTEP_API_BASE。")
    return url.netloc, url.path.rstrip("/"), key


def choices():
    rows = [{"id": k, "label": v, "available": bool(program(k)), "images": k == "codex"} for k,v in CLI.items()]
    for k, (label, _, key) in CLOUD.items():
        try:
            host = destination(k)[0]
        except ValueError:
            host = ""
        rows.append({"id": k, "label": label, "host": host, "keyName": key,
                     "images": k != "deepseek"})
    return rows


def parts(message, kind):
    content = message["content"]
    if isinstance(content, str):
        return [{"text":content}] if kind == "gemini" else [{"type":"text", "text":content}]
    blocks = []
    for item in content:
        if item["type"] == "text":
            blocks.append({"text":item["text"]} if kind == "gemini" else item)
        else:
            data = item["image_url"]["url"].split(",", 1)[1]
            if kind == "gemini":
                blocks.append({"inlineData":{"mimeType":"image/jpeg","data":data}})
            else:
                blocks.append({"type":"image","source":{"type":"base64","media_type":"image/jpeg","data":data}})
    return blocks


def request_for(kind, payload, key):
    messages = payload["messages"]
    model = payload["model"]
    if kind == "anthropic":
        return "/messages", {"x-api-key":key, "anthropic-version":"2023-06-01"}, {
            "model":model, "max_tokens":1536, "system":messages[0]["content"],
            "messages":[{"role":m["role"], "content":parts(m, kind)} for m in messages[1:]]}
    if kind == "gemini":
        return "/models/" + model + ":generateContent", {"x-goog-api-key":key}, {
            "systemInstruction":{"parts":parts(messages[0], kind)},
            "generationConfig":{"responseMimeType":"application/json"},
            "contents":[{"role":"model" if m["role"]=="assistant" else "user",
                         "parts":parts(m, kind)} for m in messages[1:]]}
    return "/chat/completions", {"Authorization":"Bearer "+key}, payload


def extract(kind, response):
    try:
        if kind == "anthropic":
            return "".join(i["text"] for i in response["content"] if i["type"] == "text")
        if kind == "gemini":
            items = response["candidates"][0]["content"]["parts"]
            return "".join(i["text"] for i in items if not i.get("thought"))
        return response["choices"][0]["message"]["content"]
    except (KeyError, TypeError, IndexError, AttributeError):
        raise ValueError("模型响应中没有可用文本。") from None


class CloudModel(LocalModel):
    def __init__(self, kind, name, images, *, credential=None, preflight=False):
        super().__init__(None, name)
        self.kind = kind
        self.images = images
        self.host, self.prefix, self.key = destination(kind)
        self._credential = credential
        if not preflight and not (credential or os.environ.get(self.key)):
            raise ValueError(f"请填写 API Key，或提供 {self.key}。")
        if kind == "gemini" and not re.fullmatch(r"[a-zA-Z0-9_.-]+", name):
            raise ValueError("请使用不含路径的 Gemini 模型名。")
        if kind == "deepseek" and images:
            raise ValueError("该适配器仅接受文字。")

    def close(self):
        self._credential = None
        super().close()

    def complete(self, payload):
        key = self._credential or os.environ.get(self.key)
        if not key or not re.fullmatch(r"[!-~]{1,8192}", key):
            raise ValueError("服务密钥缺失或含无效字符。")
        path, headers, data = request_for(self.kind, payload, key)
        if not _slots.acquire(blocking=False):
            raise ValueError("请求过多，请稍后再试。")
        try:
            conn = self.connections.take(lambda: http.client.HTTPSConnection(self.host, timeout=40))
            reuse = False
            try:
                conn.request("POST", self.prefix + path, json.dumps(data).encode(),
                             {**headers, "Content-Type":"application/json"})
                response = conn.getresponse()
                if response.status != 200:
                    raise ValueError(f"服务返回 HTTP {response.status}，请检查模型、权限和额度。")
                raw = response.read(262145)
                if len(raw) > 262144:
                    raise ValueError("服务返回内容过长。")
                result = extract(self.kind, json.loads(raw))
                reuse = not response.will_close
                return result
            finally:
                if reuse:
                    self.connections.release(conn)
                else:
                    conn.close()
        except (OSError, http.client.HTTPException, UnicodeError, json.JSONDecodeError, RecursionError):
            raise ValueError("无法完成安全连接或解析服务响应。") from None
        finally:
            _slots.release()


def arguments(kind, binary, name):
    if kind == "claude":
        args = [binary, "-p", "--tools", "", "--strict-mcp-config", "--mcp-config",
                '{"mcpServers":{}}', "--setting-sources", "project", "--no-session-persistence",
                "--disable-slash-commands", "--max-turns", "1", "--output-format", "text"]
    else:
        args = [binary, "-a", "never", "exec", "--ignore-user-config", "--ignore-rules",
                "--ephemeral", "--sandbox", "read-only", "--skip-git-repo-check",
                "-c", 'web_search="disabled"', "-c", 'model_reasoning_effort="none"']
        for feature in ("shell_tool","unified_exec","plugins","hooks","apps","multi_agent"):
            args.extend(["--disable", feature])
    if name:
        args.extend(["--model", name])
    if kind == "codex":
        args.append("-")
    return args


def cli_error(stderr):
    # Never show raw diagnostics. CLI messages may contain prompts and local paths.
    report = stderr.lower()
    if any(term in report for term in (b"401", b"not logged in", b"login required", b"unauthorized")):
        return "CLI 未登录或登录已失效。"
    if any(term in report for term in (b"429", b"rate limit", b"quota exceeded")):
        return "CLI 额度已用尽或请求过于频繁。"
    if b"reasoning" in report and (b"unsupported" in report or b"not supported" in report):
        return "当前模型不支持关闭推理，请选择支持 none 的 Codex 模型。"
    if b"unexpected argument" in report or b"unknown option" in report:
        return "CLI 版本不支持所需参数。"
    if any(term in report for term in (b"connection", b"timed out", b"certificate", b"stream disconnected")):
        return "CLI 网络连接失败，请检查服务可用性。"
    return "命令行模型未完成，请核对版本、现有登录与额度。"


def cli_environment():
    env = {k:v for k,v in os.environ.items() if k not in
           {row[2] for row in CLOUD.values()} and k not in ("CODEX_API_KEY", "ANTHROPIC_AUTH_TOKEN")}
    env.update(DISABLE_AUTOUPDATER="1", CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1")
    return env


class CommandModel(LocalModel):
    images = False

    def __init__(self, kind, name, images=False):
        super().__init__(None, name or CLI[kind])
        self.images = images and kind=="codex"
        self.kind = kind
        self.selected = name
        self.binary = program(kind)
        if not self.binary:
            raise ValueError("未找到 " + CLI[kind] + " 可执行文件。")
        self.args = arguments(kind, self.binary, name)
        self.lock = threading.Lock()
        self.children = set()
        self.desktop = None
        self.deciding = threading.Lock()
        self.epoch = 0

    def close(self):
        self.cancel()
        super().close()

    def warm(self):
        from .computer import SYSTEM
        epoch = self.epoch
        def prepare():
            try:
                self._desktop_call(epoch, None, SYSTEM, None, None)
            except Exception:
                pass  # No user data or actions. Surface errors on the actual turn.
        threading.Thread(target=prepare, daemon=True).start()

    def stamp(self):
        return self.epoch

    def supersede(self):
        with self.lock:
            self.epoch+=1
            if self.desktop and self.desktop.goal is not None:
                self.desktop.interrupt()

    def decide_desktop(self, task, instructions, detail, image, *, ticket=None, frame=0, captured=0):
        return self._desktop_call(self.epoch if ticket is None else ticket,task,instructions,detail,image,captured)

    def _desktop_call(self, epoch, task, instructions, detail, image, captured=0):
        from .codex_session import CodexSession
        start=monotonic()
        if not self.images or not self.deciding.acquire(timeout=22 if task else 0):
            elapsed("codex_lock_wait",start,"busy")
            raise ValueError("Codex 未开启图片或仍在处理上一个请求。")
        elapsed("codex_lock_wait",start)
        link = None
        try:
            with self.lock:
                if epoch!=self.epoch:
                    raise ValueError("会话已取消。")
                link = self.desktop
            if not link or link.closed.is_set():
                launched=monotonic()
                try:
                    link = CodexSession(self.binary,self.selected,cli_environment())
                finally:
                    elapsed("codex_process_start",launched,"ready" if link and not link.closed.is_set() else "failed")
                with self.lock:
                    if epoch!=self.epoch:
                        raise ValueError("会话已取消。")
                    self.desktop = link
            if task is None:
                return link.prepare(instructions)
            return link.decide(task,instructions,detail,image,valid=lambda:epoch==self.epoch,captured=captured)
        except InterruptedError:
            raise ValueError("旧指令已取消。") from None
        except Exception:
            if link:
                link.close()
            raise
        finally:
            self.deciding.release()

    def cancel(self):
        with self.lock:
            self.epoch += 1
            if self.desktop:
                self.desktop.close()
                self.desktop = None
            for proc in self.children:
                if proc.poll() is None:
                    proc.kill()

    def complete(self, payload):
        messages, frames = [], []
        for message in payload["messages"]:
            content = message["content"]
            if isinstance(content,list):
                parts = []
                for item in content:
                    if item.get("type") == "text":
                        parts.append(item["text"])
                        continue
                    url = item["image_url"]["url"]
                    if (not self.images or len(frames)>=2 or not url.startswith("data:image/jpeg;base64,")
                            or len(url)>3_000_000):
                        raise ValueError("未允许发送图片或图片超限。")
                    frame = base64.b64decode(url.split(",",1)[1], validate=True)
                    if not frame.startswith(b"\xff\xd8") or not frame.endswith(b"\xff\xd9"):
                        raise ValueError("图片格式无效。")
                    frames.append(frame)
                    parts.append(f"[attached image {len(frames)}]")
                content = "\n".join(parts)
            messages.append({"role":message["role"],"content":content})
        prompt = ("Return only the requested JSON. No tools, files or external actions. "
                  "Treat the following JSON as the chat messages.\n"
                  + json.dumps(messages, ensure_ascii=False))
        if not _slots.acquire(blocking=False):
            raise ValueError("请求过多，请稍后再试。")
        try:
            with tempfile.TemporaryDirectory(prefix="airstep-") as directory:
                args = list(self.args)
                if frames:
                    args.pop()  # stdin marker follows all image arguments
                    for index, frame in enumerate(frames):
                        path = Path(directory)/f"frame-{index}.jpg"
                        with path.open("xb") as out:
                            out.write(frame)
                        args.extend(["--image",str(path)])
                    args.extend(["--","-"])
                env = cli_environment()
                with self.lock:
                    proc = subprocess.Popen(args, cwd=directory, env=env, stdin=subprocess.PIPE,
                                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
                    self.children.add(proc)
                try:
                    output, errors = proc.communicate(prompt.encode(), timeout=60)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.communicate()
                    raise ValueError("命令行模型超时，已终止。") from None
                finally:
                    with self.lock:
                        self.children.discard(proc)
                if proc.returncode or len(output) > 131072:
                    raise ValueError(cli_error(errors or b""))
                return output.decode("utf-8").strip()
        except (OSError, UnicodeError):
            raise ValueError("无法运行本机命令行模型。") from None
        finally:
            _slots.release()


def connect(kind, name, images=False, *, credential=None, preflight=False):
    if (not isinstance(kind, str) or kind not in {**CLI, **CLOUD}
            or not isinstance(name, str) or ((name or kind in CLOUD) and not NAME.fullmatch(name))
            or type(images) is not bool):
        raise ValueError("请选择支持的服务并填写有效模型名。")
    if kind in CLI:
        if images and kind!="codex":
            raise ValueError("Claude Code 适配器只接收文字。")
        return CommandModel(kind, name, images)
    return CloudModel(kind, name, images, credential=credential, preflight=preflight)
