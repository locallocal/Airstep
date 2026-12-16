import json
import os
from pathlib import Path
from unittest import TestCase
from unittest.mock import patch, Mock

from airstep.connections import CLOUD, connect, destination
from airstep.server import Server
from airstep.session import Session
from tests.test_automation import picture


class ProviderTests(TestCase):
    def test_cli_text_only_and_no_shell(self):
        for kind in ("codex", "claude"):
            with self.subTest(kind=kind), patch("airstep.connections.program",return_value="/fixture"), \
                    patch("airstep.connections.subprocess.Popen") as spawn:
                proc = spawn.return_value
                proc.returncode = 0
                proc.communicate.return_value = (b'{"reply":"ok","steps":["scroll -1"]}', None)
                model = connect(kind, "")
                answer = Session(model, Mock(), auto=True).ask("look around", picture())
                self.assertNotIn("ticket", answer)
                argv = spawn.call_args.args[0]
                if kind=="codex":
                    self.assertIn('model_reasoning_effort="none"', argv)
                self.assertIn("read-only" if kind == "codex" else "--tools", argv)
                self.assertNotIn("look around", argv)
                self.assertFalse(spawn.call_args.kwargs.get("shell",False))
                self.assertNotIn(b"base64", proc.communicate.call_args.args[0])
                if kind=="claude":
                    with self.assertRaises(ValueError):
                        connect(kind, "", True)

    def test_codex_images_require_explicit_consent_and_are_temporary(self):
        with patch("airstep.connections.program",return_value="/fixture"), patch("airstep.connections.subprocess.Popen") as spawn:
            proc = spawn.return_value
            proc.returncode = 0
            paths = []
            def run(prompt, timeout):
                args = spawn.call_args.args[0]
                for index, flag in enumerate(args):
                    if flag=="--image":
                        paths.append(Path(args[index+1]))
                        self.assertTrue(paths[-1].read_bytes().startswith(b"\xff\xd8"))
                self.assertNotIn(b"base64",prompt)
                self.assertNotIn(b"data:image",prompt)
                return b'{"pass":true,"evidence":"fixture"}', b""
            proc.communicate.side_effect=run
            model=connect("codex","",True)
            self.assertEqual(model.verify("task","step",picture(),picture(2),True),"fixture")
            self.assertEqual(len(paths),2)
            self.assertFalse(any(path.exists() for path in paths))

    def test_cli_stop_terminates_process(self):
        with patch("airstep.connections.program",return_value="/fixture"), \
             patch("airstep.connections.subprocess.Popen") as spawn:
            session = Session(connect("codex",""))
            proc = spawn.return_value
            proc.poll.return_value = None
            def block(*args, **kwargs):
                session.stop()
                return b'{"reply":"late","steps":[]}', None
            proc.communicate.side_effect = block
            proc.returncode = 0
            with self.assertRaises(ValueError):
                session.ask("what is on screen")
            proc.kill.assert_called_once()
            self.assertFalse(session.history)

    def test_unknown_or_unsafe_configuration(self):
        with Server() as app:
            form = dict(provider="codex", model="", modelPort=None, sttName="", sttPort=None,
                        consent=False, images=False)
            with self.assertRaises(ValueError):
                app.configure(form, "0")
            with self.assertRaises(ValueError):
                app.configure(dict(form, consent=True, provider="exec"), "0")
        for name in ["--danger", "bad\nvalue", "a b"]:
            with self.assertRaises(ValueError):
                connect("codex", name)
        for url in ["http://example.org", "https://user:pass@example.org", "https://x/path?a",
                    "https://x/../y", "https://x/#frag", "https://x\\evil.org"]:
            with patch.dict(os.environ, AIRSTEP_API_BASE=url), self.assertRaises(ValueError):
                destination("custom")

    def test_protocol_matrix_and_image_consent(self):
        for kind, (_, _, key) in CLOUD.items():
            with self.subTest(kind=kind), patch.dict(os.environ, {key:"test-placeholder",
                 "AIRSTEP_API_BASE":"https://api.example.org/v1"}), \
                 patch("airstep.connections.http.client.HTTPSConnection") as https:
                response = https.return_value.getresponse.return_value
                response.status = 200
                reply = '{"reply":"ok","steps":[]}'
                response.read.return_value = json.dumps({
                    "choices":[{"message":{"content":reply}}],
                    "content":[{"type":"text","text":reply}],
                    "candidates":[{"content":{"parts":[{"text":reply}]}}]}).encode()
                for enabled in [False,True] if kind != "deepseek" else [False]:
                    client = connect(kind,"my-model", enabled)
                    self.assertEqual(client.chat("hello", picture(), []), ("ok", []))
                    method,path,body,headers = https.return_value.request.call_args.args
                    self.assertEqual(method,"POST")
                    self.assertIn("test-placeholder", str(headers))
                    self.assertNotIn(b"test-placeholder", body)
                    self.assertEqual(picture()["url"].split(",")[1].encode() in body, enabled)
                    self.assertTrue(path.endswith({"anthropic":"/messages","gemini":":generateContent"}.get(
                        kind, "/chat/completions")))
                response.status = 302
                with self.assertRaisesRegex(ValueError, "302"):
                    client.chat("hello",None,[])

    def test_bad_key_cannot_surface_raw_header(self):
        with patch.dict(os.environ, OPENAI_API_KEY="private-test\nvalue"):
            with self.assertRaises(ValueError) as problem:
                connect("openai","demo").chat("test", None, [])
        self.assertNotIn("private-test", str(problem.exception))

    def test_cli_error_redaction(self):
        from airstep.connections import cli_error
        for error in [b"401", b"connection", b"unknown option", b"quota exceeded", b"other"]:
            self.assertNotIn("private-test", cli_error(error+b" private-test"))

    def test_completed_http_roundtrip_local_only(self):
        from http.server import BaseHTTPRequestHandler, HTTPServer
        import threading
        from airstep.providers import LocalModel

        requests = []

        class Backend(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                requests.append(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
                reply = json.dumps({"reply":"demo", "steps":["scroll -1"]})
                self.send_response(200)
                self.end_headers()
                self.wfile.write(json.dumps({"choices":[{"message":{"content":reply}}]}).encode())

        with HTTPServer(("127.0.0.1",0), Backend) as backend:
            worker = threading.Thread(target=backend.handle_request, daemon=True)
            worker.start()
            result = Session(LocalModel(backend.server_port,"demo")).ask("查看列表", picture())
            worker.join(timeout=2)
        self.assertIn("未执行", result["reply"])
        self.assertEqual(requests[0]["messages"][-1]["content"][1]["image_url"]["url"], picture()["url"])

    def test_fenced_output_still_crosses_gate(self):
        from airstep.providers import LocalModel
        model = LocalModel(8080, "demo")
        for line in ("press tab", "exec ls"):
            model.complete = Mock(return_value='```json\n{"reply":"ok","steps":["' + line + '"]}\n```')
            if line == "press tab":
                self.assertEqual(Session(model).ask("list")["steps"], [line])
            else:
                with self.assertRaises(ValueError):
                    Session(model).ask("list")
