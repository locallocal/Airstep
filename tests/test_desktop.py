"""No native imports. Fake listeners and controllers for all three platforms."""
import sys
import threading
import unittest
from types import SimpleNamespace
from unittest.mock import Mock, patch

from airstep.desktop import Guard, armed, backend, drive, emit
from airstep.planning import Action, parse

KEY = SimpleNamespace(esc="escape", f8="f8", tab="tab", down="down")


class DesktopTests(unittest.TestCase):
    def setUp(self):
        self.cancel = threading.Event()
        self.guard = Guard(self.cancel, KEY)
        self.keyboard = Mock(Key=KEY)
        self.mouse = Mock()

    def test_linux_platform(self):
        self.assertIsNone(backend("Linux", {}))
        self.assertIsNone(backend("Linux", {"DISPLAY": ":0", "XDG_SESSION_TYPE": "wayland"}))
        self.assertIsNone(backend("Linux", {"DISPLAY": ":0", "XDG_SESSION_TYPE": "x11",
                                            "WAYLAND_DISPLAY": "wayland-0"}))
        self.assertIsNone(backend("unknown", {}))

    def test_esc(self):
        self.guard.press(KEY.esc)
        self.assertTrue(self.cancel.is_set())

    def test_no_modifier_chord(self):
        ctrl = Mock()
        ctrl.name = "ctrl_l"
        self.guard.move(1, 1)
        self.guard.press(ctrl)
        self.guard.press(KEY.f8)
        self.guard.release(KEY.f8)
        self.assertFalse(self.guard.ready.is_set())
        self.guard.release(ctrl)
        self.guard.press(KEY.f8)
        self.guard.release(KEY.f8)
        self.assertTrue(self.guard.ready.is_set())

    def test_no_evidence_or_injected(self):
        self.guard.press(KEY.f8)
        self.guard.release(KEY.f8)
        self.assertFalse(self.guard.ready.is_set())
        self.guard.move(10, 20)
        self.guard.press(KEY.f8, True)
        self.guard.release(KEY.f8, True)
        self.assertFalse(self.guard.ready.is_set())

    def test_takeover(self):
        for interrupt in [lambda: self.guard.move(2, 4), lambda: self.guard.press(KEY.tab),
                          lambda: self.guard.activity(0, 0)]:
            self.guard.move(1, 1)
            self.guard.press(KEY.f8)
            self.guard.release(KEY.f8)
            self.assertTrue(self.guard.ready.is_set())
            interrupt()
            self.assertTrue(self.cancel.is_set())
            self.setUp()

    def test_release_on_error(self):
        ctl = self.keyboard.Controller.return_value
        ctl.press.side_effect = RuntimeError()
        with self.assertRaises(RuntimeError):
            emit(parse("press tab"), self.mouse, self.keyboard, self.cancel, lambda: True)
        ctl.release.assert_called_once_with(KEY.tab)

    def test_abort_before_event(self):
        for action in ["press tab", "click", "scroll -1"]:
            with self.assertRaises(ValueError):
                emit(parse(action), self.mouse, self.keyboard, self.cancel, lambda: False)
        self.mouse.Controller.return_value.scroll.assert_not_called()
        self.mouse.Controller.return_value.press.assert_not_called()
        self.keyboard.Controller.return_value.press.assert_not_called()

    def test_revalidate(self):
        for action in [Action("type", "raw text"), Action("click", "1 2"),
                       Action("press", "enter"), Action("scroll", "-999")]:
            with self.assertRaises(ValueError):
                emit(action, self.mouse, self.keyboard, self.cancel, lambda: True)
        self.mouse.Controller.assert_not_called()
        self.keyboard.Controller.assert_not_called()

    def test_native_pointer_travel_and_takeover(self):
        for system, suffix in [("Windows", "win32"), ("Linux", "xorg")]:
            for event in ("on_click", "on_scroll", "on_press"):
                with self.subTest(system=system, event=event):
                    cancel = threading.Event()
                    mouse, keyboard = Mock(), Mock(Key=KEY)
                    for device in (mouse, keyboard):
                        device.Listener.__module__ = device.Controller.__module__ = "pynput._" + suffix
                    info = dict(system=system, backend=suffix, pynput=True)
                    package = SimpleNamespace(mouse=mouse, keyboard=keyboard)
                    with patch.dict(sys.modules, {"pynput": package}), patch(
                            "airstep.desktop.capabilities", return_value=info), patch(
                            "airstep.desktop.modifiers_down", return_value=False), patch(
                            "airstep.desktop.foreground", return_value=9), patch(
                            "airstep.desktop.scroll_target_matches", return_value=False), armed(cancel, direct=True) as send:
                        callbacks = mouse.Listener.call_args.kwargs
                        self.assertIsNone(callbacks["on_move"])
                        send(parse("press tab"))
                        self.assertFalse(cancel.is_set())
                        with self.assertRaises(ValueError):
                            send(parse("scroll -3"))
                        mouse.Controller.return_value.scroll.assert_not_called()
                        if event=="on_click":
                            callbacks[event](1, 1, SimpleNamespace(name="left"), True)
                        elif event=="on_scroll":
                            callbacks[event](1, 1, 0, 1)
                        else:
                            keyboard.Listener.call_args.kwargs[event](KEY.esc)
                        self.assertTrue(cancel.is_set())

    def test_backend_dispatch(self):
        env = {"XDG_SESSION_TYPE": "x11", "DISPLAY": ":0"}
        for system, suffix, command in [("Windows", "win32", "press tab"),
                                        ("Darwin", "darwin", "click"),
                                        ("Linux", "xorg", "scroll -3")]:
            with self.subTest(system=system):
                self.assertEqual(backend(system, env), suffix)
                mouse, keyboard = Mock(), Mock(Key=KEY)
                for device in (mouse, keyboard):
                    device.Listener.__module__ = device.Controller.__module__ = "pynput._" + suffix
                    device.Listener.return_value.running = True
                def move():
                    mouse.Listener.call_args.kwargs["on_move"](3, 3)
                def confirm():
                    keyboard.Listener.call_args.kwargs["on_press"](KEY.f8)
                    keyboard.Listener.call_args.kwargs["on_release"](KEY.f8)
                mouse.Listener.return_value.start.side_effect = move
                keyboard.Listener.return_value.start.side_effect = confirm
                package = SimpleNamespace(mouse=mouse, keyboard=keyboard)
                info = {"backend": suffix, "pynput": True}
                with patch.dict(sys.modules, {"pynput": package}), patch(
                        "airstep.desktop.capabilities", return_value=info), patch.object(
                        self.cancel, "wait", return_value=False):
                    drive(parse(command), self.cancel)
                if system == "Windows":
                    keyboard.Controller.return_value.release.assert_called_once_with(KEY.tab)
                elif system == "Darwin":
                    mouse.Controller.return_value.release.assert_called_once_with(mouse.Button.left)
                else:
                    mouse.Controller.return_value.scroll.assert_called_once_with(0, -3)
                for device in (mouse, keyboard):
                    device.Listener.return_value.stop.assert_called_once()
