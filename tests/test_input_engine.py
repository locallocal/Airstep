"""Scripted model and OS doubles. Does not contact a provider or send desktop input."""
import base64
from contextlib import contextmanager
import json
import os
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from airstep.computer import Computer, validate
from airstep.linux_input import LinuxInput
from airstep.portable import execute
from airstep.session import Session
from airstep.windows_input import WindowsInput, event_filter, STAMP, WORKER
from tests.test_computer import frame, proposal


def model_for(*steps):
    model = Mock(images=True)
    model.name = "fixture"
    model.complete.side_effect = [json.dumps(proposal(*step)) for step in steps]
    return model


class InputPolicyTests(unittest.TestCase):
    def test_coordinates_and_literal_only(self):
        for system in ("Darwin", "Windows", "Linux"):
            for point in ("0,999", "999,0", "500,477"):
                self.assertEqual(validate(proposal("focus", point), "输入甲", system), ("focus", point))
            for bad in ("1000,1", "-1,0", "０,0", "1.0,2", "4,5,6", "1;2", "0, 2"):
                with self.assertRaises(ValueError):
                    validate(proposal("focus", bad), "输入甲", system)
            for bad in ("甲\n", "screen text", "API key", " 甲", "甲"*257):
                with self.assertRaises(ValueError):
                    validate(proposal("type", bad), "输入 甲 API key" + "甲"*257, system)
            self.assertEqual(validate(proposal("type", "轨道 🌍"), "输入轨道 🌍", system), ("type", "轨道 🌍"))

    def test_caret_only_requires_receipt_and_new_frame(self):
        model = model_for(("focus", "050,070"), ("type", "甲", True), ("done", "", True))
        turn = Computer(model, "输入甲", "Darwin")
        self.assertEqual(turn.decide(frame(1), frame=1), {"step": "focus 50,70"})
        for index, verified, focus in [(1, True, "text"), (2, False, "text"), (2, True, "unknown")]:
            with self.assertRaises(ValueError):
                turn.decide(frame(1), focus, frame=index, input_verified=verified)
        self.assertEqual(turn.decide(frame(1), "text", frame=2, input_verified=True), {"step": "type 甲"})
        self.assertIn("reply", turn.decide(frame(2), "text", frame=3, input_verified=True))
        self.assertEqual(model.complete.call_count, 3)
        body = model.complete.call_args.args[0]["messages"][-1]["content"][0]["text"]
        self.assertTrue(json.loads(body)["inputVerified"])

    def test_already_focused_address_can_be_replaced_without_selection(self):
        for steps in [[], [("location", "")]]:
            model = model_for(*steps, ("type", "太空新闻", bool(steps)), ("enter", "", True))
            turn = Computer(model, "搜索太空新闻", "Darwin")
            if steps:
                self.assertEqual(turn.decide(frame(1), "address", frame=1), {"step": "location "})
            self.assertEqual(turn.decide(frame(1), "address", frame=2, input_verified=True), {"step": "type 太空新闻"})
            self.assertEqual(turn.decide(frame(2), "address", frame=3, input_verified=True), {"step": "enter "})

    def test_unknown_partial_wrong_focus_and_replay(self):
        for system in ("Darwin", "Windows", "Linux"):
            model = model_for(("type", "甲"), ("type", "甲"))
            turn = Computer(model, "输入甲", system)
            self.assertEqual(turn.decide(frame(1), "text", partial=True), {"step": "wait -"})
            with self.assertRaisesRegex(ValueError, "焦点"):
                turn.decide(frame(1), "unknown")
            model = model_for(("focus", "1,2"), ("focus", "001,002", True))
            turn = Computer(model, "输入甲", system)
            turn.decide(frame(1))
            with self.assertRaisesRegex(ValueError, "重复"):
                turn.decide(frame(2), "text")
        turn = Computer(model_for(("location", "")), "搜索太空新闻", "Darwin")
        turn.decide(frame(1), "browser")
        with self.assertRaisesRegex(ValueError, "地址栏"):
            turn.decide(frame(2), "text", input_verified=True)

    def test_switch_apps_by_explicit_name_only(self):
        goal = "切换到 Orion 查看画面，再切换到 Atlas"
        turn = Computer(model_for(("switch","Orion"), ("switch","Atlas",True), ("done","",True)),goal,"Darwin")
        self.assertEqual(turn.decide(frame(1)), {"step":"switch Orion"})
        self.assertEqual(turn.decide(frame(2)), {"step":"switch Atlas"})
        self.assertIn("reply", turn.decide(frame(3)))
        for system, name in [("Darwin","Other"), ("Windows","Atlas"), ("Linux","Atlas")]:
            with self.assertRaises(ValueError):
                validate(proposal("switch", name), goal, system)

    def test_receipt_cannot_justify_any_action(self):
        turn = Computer(model_for(("scroll", "3")), "向上滚动", "Linux")
        turn.decide(frame(1))
        with self.assertRaisesRegex(ValueError, "未变化"):
            turn.decide(frame(1), "text", input_verified=True)


class PortableTests(unittest.TestCase):
    @contextmanager
    def environment(self, system, engine, model):
        @contextmanager
        def arm(cancel, direct):
            self.assertTrue(direct)
            yield Mock()
        session = Session(model, arm=arm)
        info = dict(backend="win32" if system=="Windows" else "xorg", pynput=True)
        with patch.dict(os.environ, AIRSTEP_DESKTOP_CONTROL="1"), \
                patch("airstep.portable.platform.system", return_value=system), \
                patch("airstep.portable.capabilities", return_value=info), \
                patch("airstep.portable.native_input", return_value=engine), \
                patch("airstep.portable.foreground", return_value=123), \
                patch("airstep.portable.capture", engine.capture):
            yield session
        engine.close.assert_called_once()
        self.assertIsNone(session.active)

    def test_focus_verify_type_verify(self):
        for system in ("Windows", "Linux"):
            model = model_for(("focus", "500,477"), ("type", "甲", True), ("done", "", True))
            engine = Mock()
            engine.observe.side_effect = ["unknown", "text", "text"]
            engine.capture.side_effect = [frame(1)]*3 + [frame(2)]
            with self.environment(system, engine, model) as session:
                self.assertIn("reply", execute(session, model, "输入甲", 0))
            self.assertEqual([c.args[:2] for c in engine.perform.call_args_list],
                             [("focus", "500,477"), ("type", "甲")])

    def test_screen_change_replans_without_old_coordinates(self):
        engine = Mock()
        engine.observe.side_effect = ["unknown", "unknown", "text"]
        engine.capture.side_effect = [frame(i) for i in (1,2,3,3,4)]
        model = model_for(("focus", "10,10"), ("focus", "500,500"), ("done","",True))
        with self.environment("Linux", engine, model) as session:
            self.assertIn("reply", execute(session, model, "聚焦文本框", 0))
        self.assertEqual(engine.perform.call_count, 1)
        self.assertEqual(engine.perform.call_args.args[:2], ("focus","500,500"))

    def test_protected_before_snapshot(self):
        engine = Mock()
        engine.observe.return_value = "protected"
        model = model_for()
        with self.environment("Windows", engine, model) as session, self.assertRaisesRegex(ValueError, "受保护"):
            execute(session, model, "输入甲", 0)
        engine.capture.assert_not_called()
        model.complete.assert_not_called()

    def test_takeover_or_focus_loss_never_replays(self):
        for cancel in (True, False):
            engine = Mock()
            engine.observe.side_effect = ["text", "unknown"]
            engine.capture.return_value = frame(1)
            model = model_for(("type", "甲"))
            with self.environment("Linux", engine, model) as session:
                if cancel:
                    engine.perform.side_effect = lambda *_: session.active.set()
                with self.assertRaisesRegex(ValueError, "接管|焦点"):
                    execute(session, model, "输入甲", 0)
                engine.perform.assert_called_once()
                model.complete.assert_called_once()


class DriverTests(unittest.TestCase):
    def test_windows_stamp_excludes_only_own_unicode_packets(self):
        for flags, key, stamp, keep in [(16,231,STAMP,False), (0,231,STAMP,True),
                                        (16,27,STAMP,True), (16,231,0,True)]:
            self.assertEqual(event_filter(0, SimpleNamespace(flags=flags, vkCode=key, dwExtraInfo=stamp)), keep)

    @patch("airstep.windows_input.unicode_input")
    def test_windows_protocol(self, send):
        self.assertLess(len(base64.b64encode(WORKER.encode("utf-16-le"))), 31000)
        driver = WindowsInput.__new__(WindowsInput)
        driver.target = 123
        for mode in ("verify", "unicode"):
            driver._request = Mock(side_effect=["prepared", mode, "pending", "verified"])
            driver.perform("type", "轨道 🌍", Mock())
            commands = [c.args[0] for c in driver._request.call_args_list]
            self.assertEqual(commands[1:], ["commitType 123", "check 123 type", "check 123 type"])
            self.assertEqual(base64.b64decode(commands[0].split()[-1]).decode(), "轨道 🌍")
        send.assert_called_once_with("轨道 🌍")

    def test_atspi_caret_and_utf8_bytes(self):
        driver = LinuxInput.__new__(LinuxInput)
        driver.api = Mock()
        driver.window = Mock()
        driver.field = Mock()
        driver.snapshot = ("前后", 1)
        driver._states = Mock()
        insert = driver.field.get_editable_text_iface.return_value.insert_text
        driver._snapshot = Mock(side_effect=[("前后", 0), ("前后", 1), ("前🌍后", 2)])
        with self.assertRaisesRegex(ValueError, "选区"):
            driver.perform("type", "🌍", Mock())
        insert.assert_not_called()
        driver.perform("type", "🌍", Mock())
        insert.assert_called_once_with(1, "🌍", 4)
        self.assertEqual(driver.receipt, (driver.window, driver.field, ("前🌍后", 2)))


class WorkerTests(unittest.TestCase):
    def test_reuses_worker_and_closes_it_on_stop(self):
        import sys
        from airstep.input_worker import InputWorker
        worker = InputWorker([sys.executable, "-B", "-u", "-c",
                              "import sys; print('ready');\nfor i,line in enumerate(sys.stdin): print(i)"])
        try:
            self.assertEqual(worker._request(None, Mock()), "ready")
            self.assertEqual(worker._request("capture", Mock()), "0")
            self.assertEqual(worker._request("capture", Mock()), "1")
            with self.assertRaisesRegex(ValueError, "接管"):
                worker._request("capture", Mock(side_effect=ValueError("接管")))
            self.assertEqual(worker._request("capture", Mock()), "2")
        finally:
            worker.close()
        self.assertIsNotNone(worker.proc.poll())
        self.assertFalse(worker.reader.is_alive())

    def test_x11_pixel_buffers_released_even_on_encode_failure(self):
        from airstep.portable import x11
        gtk = Mock()
        gtk.gdk_get_default_root_window.return_value = 123
        gtk.gdk_window_get_width.return_value = 1920
        gtk.gdk_window_get_height.return_value = 1080
        gtk.gdk_pixbuf_get_from_window.return_value = 5
        gtk.gdk_pixbuf_scale_simple.return_value = 7
        gtk.gdk_pixbuf_save_to_buffer.return_value = False
        with self.assertRaises(RuntimeError):
            x11(gtk)
        self.assertEqual([c.args[0].value for c in gtk.g_object_unref.call_args_list], [7,5])
