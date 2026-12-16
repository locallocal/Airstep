import threading
import unittest
from unittest.mock import Mock, patch

from airstep.automation import Run
from airstep.server import Server
from airstep.session import Session, read_frame
from airstep.vision import Vision
from tests.test_automation import picture


class LiveTests(unittest.TestCase):
    def test_followup_only_for_recent_single_direct_scroll(self):
        session = Session(executor=Mock())
        initial = session.ask("往下滚")
        more = session.ask("再多一点")
        self.assertEqual(more["steps"], ["scroll -1"])
        self.assertNotEqual(initial["ticket"], more["ticket"])
        self.assertIn("planMs", more)
        session.stop()
        with self.assertRaises(ValueError):
            session.ask("再来一次")
        session.ask("click")
        with self.assertRaises(ValueError):
            session.ask("again")
        session.ask("scroll 1")
        with patch("airstep.session.time.monotonic", return_value=float("inf")):
            with self.assertRaises(ValueError):
                session.ask("again")
        session.executor.assert_not_called()

    def test_read_only_guide_never_enters_model_history_or_speech(self):
        model, drive = Mock(), Mock()
        session = Session(model, drive, auto=True)
        session.reader = Mock(return_value=[{"text": "Airstep 搜索", "box": [0, .4, .2, .6]},
                                            {"text": "other", "box": [0, 0, .2, .4]}])
        result = session.ask("找到 搜索", picture())
        self.assertEqual(result["lines"], ["Airstep 搜索"])
        self.assertEqual(len(result["regions"]), 1)
        self.assertNotIn("搜索", result["summary"])
        self.assertNotIn("ticket", result)
        self.assertEqual(len(session.ask("读屏", picture())["lines"]), 2)
        self.assertFalse(session.history)
        model.chat.assert_not_called()
        drive.assert_not_called()
        for bad in ["找到 密码", "找到 删除"]:
            with self.assertRaises(ValueError):
                session.ask(bad, picture())
        with self.assertRaises(ValueError):
            session.ask("读屏")
        self.assertEqual(session.reader.call_count, 2)

    def test_cancel_during_ocr_never_returns_result(self):
        session = Session()
        def reader(frame):
            session.stop()
            return []
        session.reader = reader
        with self.assertRaisesRegex(ValueError, "取消"):
            session.ask("读取屏幕文字", picture())

    def test_reader_failure_releases_slot(self):
        reader = Vision("fixture")
        with patch("airstep.vision.subprocess.run", side_effect=[OSError(), Mock(stdout=b"[]")]):
            with self.assertRaises(ValueError):
                reader(picture())
            self.assertEqual(reader(picture()), [])

    def test_no_downgrade_or_replayed_frame_sequence(self):
        session = Session(executor=Mock())
        session.ask("下一页", dict(picture(), sequence=8))
        run = Run(session.pending, threading.Event())
        run.request = "test"
        for sample in [picture(), dict(picture(), sequence=8), dict(picture(), sequence=7)]:
            with self.assertRaises(ValueError):
                run.poll(session.pending.ticket, "test", read_frame(sample))
        run.poll(session.pending.ticket, "test", read_frame(dict(picture(), sequence=9)))
        self.assertTrue(run.ready.is_set())

    def test_bad_sequence(self):
        for value in [0, -1, "1", None, True, 2**53]:
            with self.assertRaises(ValueError):
                read_frame(dict(picture(), sequence=value))


class SetupTests(unittest.TestCase):
    def setUp(self):
        self.app = Server()
        self.addCleanup(self.app.server_close)
        self.form = dict(modelPort=8080, model="test:small", sttPort=None, sttName="")

    def test_change_is_ephemeral_and_forgets_old_context(self):
        self.app.session.history.append({"role":"user","content":"old"})
        info = self.app.configure(self.form, "0")
        self.assertEqual(info["profile"], 1)
        self.assertFalse(self.app.session.history)
        self.assertEqual(self.app.session.model.port, 8080)
        self.assertIsNone(self.app.stt)
        with self.assertRaises(ValueError):
            self.app.check_profile("0")
        self.app.configure(dict(self.form, modelPort=None, model=""), "1")
        self.assertIsNone(self.app.session.model)

    def test_invalid_settings_do_not_replace_service(self):
        for change in [dict(modelPort=True), dict(modelPort=70000),
                       dict(modelPort=self.app.server_port), dict(modelPort="http://remote"),
                       dict(sttName="bad\r\nname", sttPort=9000), dict(drive=True),
                       dict(modelPort=None), dict(model=""), dict(sttName=[])]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.app.configure(dict(self.form, **change), "0")
        self.assertEqual(self.app.info["profile"], 0)

    def test_cannot_change_live_provider(self):
        with Server(enable_drive=True) as app, self.assertRaises(ValueError):
            app.configure(self.form, "0")
