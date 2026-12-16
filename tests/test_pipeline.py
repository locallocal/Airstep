import base64
import http.client
import json
import threading
import unittest
from unittest.mock import Mock, patch

from airstep.providers import LocalModel, transcribe
from airstep.server import Server
from airstep.session import Session, read_frame

FRAME = {"width": 10, "height": 20, "url": "data:image/jpeg;base64," +
         base64.b64encode(b"\xff\xd8mock\xff\xd9").decode()}


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.executor = Mock()
        self.model = Mock()
        self.session = Session(self.model, self.executor)

    def test_quick_route(self):
        for text, step in [("向下滚动。", "scroll -3"), ("下一页", "press page_down"),
                           ("click", "click"), ("按下制表键", "press tab")]:
            result = self.session.ask(text)
            self.assertEqual(result["steps"], [step])
            self.assertIn("ticket", result)
        self.executor.assert_not_called()
        self.model.chat.assert_not_called()

    def test_preview_without_driver(self):
        result = Session().ask("scroll 2")
        self.assertNotIn("ticket", result)
        self.assertIn("未执行", result["reply"])

    def test_summary_steps_omit_typed_content(self):
        result = self.session.ask("type sample")
        self.assertNotIn("sample", result["summary"])
        self.assertIn("6 个字符", result["summary"])
        self.assertIn("下一页键", self.session.ask("下一页")["summary"])

    def test_preview_for_compound_or_type(self):
        for text in ["press tab;click", "输入 hello", "click 1 1"]:
            self.assertNotIn("ticket", self.session.ask(text, FRAME))
        self.executor.assert_not_called()

    def test_reject_risk_and_bad_arguments(self):
        for text in ["支付 20", "type password", "send it", "scroll 0", "scroll -6",
                     "press enter", "click -1 3", "type a\nb", "click;bad", "click;" * 7,
                     "click 10 1", "click 1 20", "press ctrl+x", "type a\u202eb"]:
            with self.subTest(text=text), self.assertRaises(ValueError):
                self.session.ask(text, FRAME)
        self.model.chat.assert_not_called()

    def test_no_frame_no_coordinates(self):
        with self.assertRaises(ValueError):
            self.session.ask("click 1 1")

    def test_frames_and_history(self):
        self.model.chat.return_value = ("建议", ["click 9 19"])
        for i in range(7):
            result = self.session.ask("看到了什么", FRAME)
            self.assertEqual(result["changed"], i == 0)
            self.assertNotIn("ticket", result)
        self.assertEqual(len(self.session.history), 8)
        self.assertNotIn("base64", str(self.session.history))
        self.session.stop(clear=True)
        self.assertEqual(self.session.history, [])

    def test_invalid_frame(self):
        for bad in [[], {}, dict(FRAME, width=True), dict(FRAME, height=1281),
                    dict(FRAME, url="https://invalid/")]:
            with self.assertRaises(ValueError):
                read_frame(bad)

    def test_model_cannot_issue_ticket(self):
        self.model.chat.return_value = ("点击", ["click"])
        self.assertNotIn("ticket", self.session.ask("打开页面"))
        for actions in [["click", "exec ls"], ["press enter"], "click", [None], ["click"]*7]:
            self.model.chat.return_value = ("test", actions)
            with self.assertRaises(ValueError):
                self.session.ask("打开页面")
        self.executor.assert_not_called()

    def test_single_use(self):
        ticket = self.session.ask("click")["ticket"]
        self.session.confirm(ticket)
        with self.assertRaises(ValueError):
            self.session.confirm(ticket)
        self.executor.assert_called_once()
        self.assertEqual(self.executor.call_args.args[0].verb, "click")

    def test_expiry_and_revocation(self):
        ticket = self.session.ask("click")["ticket"]
        with patch("airstep.session.time.monotonic", return_value=float("inf")), self.assertRaises(ValueError):
            self.session.confirm(ticket)
        for text in ["停止", "press tab"]:
            ticket = self.session.ask("click")["ticket"]
            self.session.ask(text)
            with self.assertRaises(ValueError):
                self.session.confirm(ticket)
        self.executor.assert_not_called()

    def test_inflight_model_discarded(self):
        def slow(*args):
            self.session.stop()
            return "迟到", ["click"]
        self.model.chat.side_effect = slow
        with self.assertRaises(ValueError):
            self.session.ask("打开页面")
        self.assertFalse(self.session.history)

    def test_interrupt_executor(self):
        def intercept(action, cancel):
            with self.assertRaises(ValueError):
                self.session.ask("click")
            self.session.stop()
            self.assertTrue(cancel.is_set())
        self.executor.side_effect = intercept
        self.session.confirm(self.session.ask("下一页")["ticket"])
        self.assertIsNone(self.session.active)


class ApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = Server()
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.thread.join()
        cls.server.server_close()

    def send(self, route="/ask", body=b'{"text":"click"}', **overrides):
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=2)
        headers = {"Origin": "http://" + self.server.host, "X-Airstep": self.server.secret}
        try:
            conn.request("POST", route, body, {**headers, **overrides})
            response = conn.getresponse()
            return response.status, json.loads(response.read())
        finally:
            conn.close()

    def test_auth(self):
        for invalid in [{"Origin": "null"}, {"Host": "localhost"}, {"X-Airstep": "fake"}]:
            self.assertEqual(self.send(**invalid)[0], 403)

    def test_bad_data(self):
        self.assertEqual(self.send(body=b"[]")[0], 400)
        self.assertEqual(self.send(body=b"bad")[0], 400)
        self.assertEqual(self.send("/confirm", b'{"ticket":"fake"}')[0], 400)

    def test_dry_end_to_end(self):
        status, result = self.send()
        self.assertEqual(status, 200)
        self.assertEqual(result["steps"], ["click"])
        self.assertNotIn("ticket", result)


class ProviderTests(unittest.TestCase):
    @patch("airstep.providers.post")
    def test_vision_payload(self, post):
        post.return_value = {"choices": [{"message": {"content": '{"reply":"OK","steps":[]}'}}]}
        self.assertEqual(LocalModel(8080, "test").chat("describe", FRAME, []), ("OK", []))
        payload = json.loads(post.call_args.args[2])
        self.assertEqual(payload["messages"][-1]["content"][1]["image_url"]["url"], FRAME["url"])
        post.return_value = {}
        with self.assertRaises(ValueError):
            LocalModel(8080, "test").chat("describe", None, [])

    @patch("airstep.providers.post")
    def test_voice_payload(self, post):
        post.return_value = {"text": " 你好 "}
        self.assertEqual(transcribe(8080, "test", b"audio", "audio/webm"), "你好")
        self.assertIn(b'filename="speech.webm"', post.call_args.args[2])
        with self.assertRaises(ValueError):
            transcribe(8080, "test", b"audio", "text/html")
