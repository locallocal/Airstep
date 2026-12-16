"""Computer use with scripted observations and model output. No device or cloud."""
import base64
from contextlib import contextmanager
import json
import os
import threading
import unittest
from unittest.mock import Mock, patch

from airstep.computer import Computer, validate, website
from airstep.portable import execute
from airstep.session import Session


def frame(index):
    return base64.b64encode(b"\xff\xd8"+bytes([index])+b"\xff\xd9").decode()


def proposal(action, value="", verified=False):
    return dict(action=action, value=value, evidence="合成测试画面", verified=verified)


class VisionTests(unittest.TestCase):
    def setUp(self):
        self.model = Mock(images=True)
        self.model.name = "fixture"

    def test_no_shortcuts(self):
        for task in ("打开浏览器","打开目录","下一页","删除文件","现在几点了"):
            with self.assertRaisesRegex(ValueError,"视觉模型"):
                Computer(None,task,"Darwin")
            self.model.complete.return_value = json.dumps(proposal("stop"))
            self.assertIn("reply",Computer(self.model,task,"Darwin").decide(frame(1)))
        self.assertEqual(self.model.complete.call_count,5)

    def test_fused_verification(self):
        self.model.complete.side_effect = [json.dumps(obj) for obj in [
            proposal("open","browser"), proposal("type","C++ 新闻",True), proposal("enter","",True), proposal("done","",True)]]
        turn = Computer(self.model,"打开浏览器，给我搜索 C++ 新闻","Darwin")
        self.assertEqual(turn.decide(frame(1)),{"step":"open 7"})
        self.assertEqual(turn.decide(frame(2),"address"),{"step":"type C++ 新闻"})
        self.assertEqual(turn.decide(frame(3),"address"),{"step":"enter "})
        self.assertIn("模型判断",turn.decide(frame(4))["reply"])
        calls = self.model.complete.call_args_list
        self.assertEqual(len(calls),4)
        for i,call in enumerate(calls):
            blocks = call.args[0]["messages"][-1]["content"]
            self.assertEqual(len(blocks),3 if i else 2)
            self.assertTrue(blocks[-1]["image_url"]["url"].endswith(frame(i+1)))

    def test_no_evidence_or_stale_frame(self):
        self.model.complete.return_value = json.dumps(proposal("scroll","3"))
        turn = Computer(self.model,"浏览上一段","Darwin")
        turn.decide(frame(1))
        with self.assertRaisesRegex(ValueError,"未变化"):
            turn.decide(frame(1))
        with self.assertRaisesRegex(ValueError,"未确认"):
            turn.decide(frame(2))
        for invalid in ["not json", "[]", '{"action":"open","value":"browser"}',
                        json.dumps(proposal("done",verified="true"))]:
            self.model.complete.return_value = invalid
            with self.assertRaises(ValueError):
                turn.decide(frame(3))

    def test_never_submit_unbound_text_or_use_a_search_template(self):
        turn=Computer(self.model,"搜索新闻","Darwin")
        self.model.complete.return_value=json.dumps(proposal("enter"))
        with self.assertRaises(ValueError):
            turn.decide(frame(1),"address")
        self.model.complete.return_value=json.dumps(proposal("search","新闻"))
        with self.assertRaises(ValueError):
            turn.decide(frame(1))
        self.model.complete.return_value=json.dumps(proposal("type","新闻"))
        turn.decide(frame(1),"address")
        self.model.complete.return_value=json.dumps(proposal("enter",verified=True))
        with self.assertRaises(ValueError):
            turn.decide(frame(2),"text")

    def test_web_scope(self):
        self.assertEqual(website("example.com","打开 example 点 com。"),"https://example.com/")
        self.assertEqual(website("https://example.org/News","访问 example.org/News"),"https://example.org/News")
        for url in ("javascript:alert(1)","http://a.com","https://a.com@evil.com","file:///etc",
                    "localhost","127.0.0.1","a.local","a.com?x=2","a.com/../foo","a.com:80","a.com/x#y"):
            with self.assertRaises(ValueError):
                website(url,"打开 "+url)
        for task in ("打开 abc.example.com", "打开 example.com.evil.com", "读屏", "打开 myexample.com"):
            with self.assertRaises(ValueError):
                website("example.com",task)

    def test_reject_side_effects(self):
        for action, value in [("shell","ls"),("click","删除"),("key","enter"),("key","delete"),
                              ("scroll","-50"),("type","from screen"),("type","hello\n"),
                              ("open","/tmp"),("search","screen text"),("trash","")]:
            with self.assertRaises(ValueError):
                validate(proposal(action,value),"输入 hello","Darwin")
        self.assertEqual(validate(proposal("type","你好"),"输入你好","Darwin"),("type","你好"))
        self.assertEqual(validate(proposal("trash"),"删除文件","Darwin"),("trash",""))
        for task in ("删除文件夹并清空废纸篓","永久删除","发送文件"):
            with self.assertRaises(ValueError):
                validate(proposal("trash"),task,"Darwin")
        with self.assertRaises(ValueError):
            Computer(self.model,"输入验证码","Darwin")

    @patch.dict(os.environ, AIRSTEP_DESKTOP_CONTROL="1")
    @patch("airstep.portable.capabilities", return_value={"backend":"fake","pynput":True})
    @patch("airstep.portable.foreground",return_value=5)
    @patch("airstep.portable.capture")
    @patch("airstep.portable.launch")
    def test_portable_fake(self,launch,capture,*_):
        @contextmanager
        def arm(cancel,direct):
            self.assertTrue(direct)
            yield Mock()
        for system in ("Linux","Windows"):
            with patch("airstep.portable.platform.system",return_value=system):
                session = Session(self.model,arm=arm)
                capture.side_effect=[frame(1),frame(1),frame(2)]
                self.model.complete.side_effect=[json.dumps(proposal("open","browser")),
                                                 json.dumps(proposal("done",verified=True))]
                self.assertIn("模型判断",execute(session,self.model,"打开浏览器",0)["reply"])
                launch.assert_called_with(system,"open","7")
                self.assertIsNone(session.active)
                capture.side_effect=[frame(1),frame(2)]
                self.model.complete.side_effect=[json.dumps(proposal("open","browser"))]
                with self.assertRaisesRegex(ValueError,"已变"):
                    execute(session,self.model,"打开浏览器",0)
        self.assertEqual(launch.call_count,2)
