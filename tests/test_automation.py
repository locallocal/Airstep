import base64
import json
import threading
import unittest
from contextlib import nullcontext
from types import SimpleNamespace
from unittest.mock import Mock, patch

from airstep.automation import Run
from airstep.desktop import Guard
from airstep.planning import parse
from airstep.providers import LocalModel
from airstep.session import Session, read_frame
from airstep.tray import command, handle


def picture(number=1, source="window"):
    data = b"\xff\xd8" + bytes([number]) + b"\xff\xd9"
    return dict(source=source, width=80, height=40,
                url="data:image/jpeg;base64," + base64.b64encode(data).decode())


class AutomationTests(unittest.TestCase):
    def setUp(self):
        self.send = Mock()
        self.arm = Mock(return_value=nullcontext(self.send))
        self.model = Mock()
        self.model.chat.return_value = ("向下浏览", ["scroll -1", "press page_down"])
        self.model.verify.return_value = "页面下移"
        self.session = Session(self.model, Mock(), auto=True, arm=self.arm)

    def request(self):
        return self.session.ask("浏览后续内容", picture())["ticket"]

    def play(self, *frames):
        ticket = self.request()
        with patch.object(Run, "capture", side_effect=[read_frame(f) for f in frames]):
            return self.session.confirm(ticket)

    def test_opt_in_and_bound_source_required(self):
        for session, frame in [(Session(self.model, Mock()), picture()),
                               (Session(self.model, auto=True), picture()),
                               (self.session, picture(source="")), (self.session, None)]:
            self.assertNotIn("ticket", session.ask("浏览", frame))
        self.arm.assert_not_called()

    def test_one_unsafe_step_keeps_entire_plan_in_preview(self):
        for line in ["click", "type sample", "click 1 2"]:
            self.model.chat.return_value = ("浏览", ["press tab", line])
            self.assertNotIn("ticket", self.session.ask("浏览", picture()))
        self.model.chat.return_value = ("发送", ["press tab"])
        self.assertNotIn("ticket", self.session.ask("浏览", picture()))

    def test_two_steps_final_goal_and_one_shot(self):
        ticket = self.request()
        with patch.object(Run, "capture", side_effect=[read_frame(picture(i)) for i in [1, 2, 2, 3]]):
            result = self.session.confirm(ticket)
        self.assertEqual(len(result["results"]), 2)
        self.assertEqual([call.kwargs["final"] for call in self.model.verify.call_args_list],
                         [False, True])
        self.assertEqual([call.args[0].describe() for call in self.send.call_args_list],
                         ["scroll -1", "press page_down"])
        self.assertTrue(self.arm.call_args.kwargs["pin"])
        with self.assertRaises(ValueError):
            self.session.confirm(ticket)

    def test_stale_before(self):
        with self.assertRaisesRegex(ValueError, "需重新规划"):
            self.play(picture(2))
        self.send.assert_not_called()

    def test_verification_negative(self):
        self.model.verify.return_value = None
        with self.assertRaisesRegex(ValueError, "未确认"):
            self.play(picture(), picture(2))
        self.send.assert_called_once()

    def test_unchanged_after(self):
        with self.assertRaisesRegex(ValueError, "没有变化"):
            self.play(picture(), picture())
        self.model.verify.assert_not_called()
        self.send.assert_called_once()

    def test_change_while_verifying(self):
        with self.assertRaisesRegex(ValueError, "需重新规划"):
            self.play(picture(), picture(2), picture(3))
        self.send.assert_called_once()

    def test_stop_while_verifying(self):
        def stop(*args, **kwargs):
            self.session.stop()
            return "迟到的验证"
        self.model.verify.side_effect = stop
        with self.assertRaisesRegex(ValueError, "已中断"):
            self.play(picture(), picture(2))
        self.send.assert_called_once()

    def test_wrong_frame_source_and_replay(self):
        self.request()
        run = Run(self.session.pending, threading.Event())
        with patch.object(run.ready, "wait") as wait:
            def receive(*args):
                nonce = run.poll(run.approval.ticket)["request"]
                with self.assertRaises(ValueError):
                    run.poll("bad", nonce, read_frame(picture()))
                run.poll(run.approval.ticket, nonce, read_frame(picture(source="other")))
                with self.assertRaises(ValueError):
                    run.poll(run.approval.ticket, nonce, read_frame(picture()))
                return True
            wait.side_effect = receive
            with self.assertRaisesRegex(ValueError, "共享源"):
                run.capture("test")

    @patch("airstep.providers.post")
    def test_verifier_rejects_ambiguous_results(self, post):
        model = LocalModel(8080, "vision")
        for response in ['{"pass":"true","evidence":"abc"}', '{"pass":true,"evidence":""}',
                         '{"pass":false,"evidence":"abc"}', "invalid"]:
            post.return_value = {"choices": [{"message": {"content": response}}]}
            self.assertIsNone(model.verify("task", "scroll -1", picture(), picture(2), True))
        post.return_value = {"choices": [{"message": {"content": '{"pass":true,"evidence":"ok"}'}}]}
        self.assertEqual(model.verify("task", "scroll -1", picture(), picture(2), True), "ok")
        parts = json.loads(post.call_args.args[2])["messages"][-1]["content"]
        self.assertEqual([p["image_url"]["url"] for p in parts[1:]],
                         [picture()["url"], picture(2)["url"]])

    def test_echo_and_takeover(self):
        cancel = threading.Event()
        guard = Guard(cancel, SimpleNamespace(tab="tab", esc="esc", f8="f8"))
        guard.down = True
        guard.ready.set()
        guard.expect(parse("press tab"), False)
        guard.press("tab", True)
        guard.release("tab", True)
        guard.expect(parse("click"), False)
        for pressed in (True, False):
            guard.click(1, 1, SimpleNamespace(name="left"), pressed, True)
        guard.expect(parse("scroll -2"), True)
        guard.scroll(1, 1, 0, -1)
        guard.scroll(1, 1, 0, -1)
        self.assertFalse(cancel.is_set())
        guard.scroll(1, 1, 0, -1)
        self.assertTrue(cancel.is_set())

    @patch("airstep.tray.webbrowser.open")
    def test_tray(self, open_panel):
        app = SimpleNamespace(session=self.session, stop_id=0)
        ticket = self.request()
        self.assertTrue(handle(app, "local", "open"))
        open_panel.assert_called_once_with("local")
        self.assertTrue(handle(app, "local", "stop"))
        with self.assertRaises(ValueError):
            self.session.confirm(ticket)
        self.assertFalse(handle(app, "local", "quit"))
        self.assertEqual(app.stop_id, 2)
        self.assertFalse(self.session.history)
        for name in ["Windows", "Darwin", "Linux"]:
            self.assertTrue(command(name))
