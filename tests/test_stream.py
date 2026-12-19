"""Real pipe and worker threads, synthetic PCM/JPEG and a scripted protocol peer."""
import base64
import json
import queue
import subprocess
import sys
import threading
import unittest

from airstep.computer import Computer
from airstep.realtime import Stream

JPEG = "/9gB/9k="
URL = "data:image/jpeg;base64," + JPEG

PEER = """
import json,sys
n = 0
for line in sys.stdin:
    data = json.loads(line)
    event = data["type"]
    print(event, file=sys.stderr, flush=True)
    if event=="session.update":
        s = data["session"]
        assert s["audio"]["input"]["format"]==dict(type="audio/pcm",rate=24000)
        print(json.dumps(dict(type="session.updated", session=s)))
    if event=="input_audio_buffer.commit":
        print(json.dumps(dict(type="input_audio_buffer.committed",item_id="sound")))
    if event=="conversation.item.create":
        parts=data["item"]["content"]
        assert parts[-1]["type"]=="input_image"
        if len(parts)>1:
            goal=parts[0]["text"]
    if event=="response.create":
        n+=1
        rid="response"+str(n)
        metadata=data["response"]["metadata"]
        if goal=="unknown": metadata={"airstep_request":"foreign"}
        print(json.dumps(dict(type="response.created",response=dict(id=rid,metadata=metadata))))
        if goal=="hold":
            continue
        print(json.dumps(dict(type="response.output_text.delta",response_id=rid,delta="{")))
        part=dict(type="output_text",text="answer"+str(n))
        msg=dict(id="reply"+str(n),type="message",content=[part])
        print(json.dumps(dict(type="response.done",response=dict(id=rid,status=goal,output=[msg]))))
    if event=="response.cancel":
        assert data["response_id"]==rid
        for status in ["cancelled","completed"]:
            print(json.dumps(dict(type="response.done",response=dict(id=rid,status=status,output=[]))))
"""


class StreamTest(unittest.TestCase):
    def setUp(self):
        self.proc = subprocess.Popen([sys.executable, "-u", "-c", PEER], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.link = Stream(self.proc)
        self.addCleanup(self.finish)

    def finish(self):
        self.link.close()
        self.proc.wait(timeout=2)
        self.proc.stderr.close()

    def test_reuse_and_retire(self):
        self.link.enqueue(("a",base64.b64encode(bytes(4800)).decode()))
        with self.link.cv:
            self.link.enqueue(("v",(7,JPEG)))
            self.assertEqual(self.link.video[1],7)
            self.link.enqueue(("v",(8,JPEG)))
            self.assertEqual(self.link.video[1],8)
            self.link.video=None
        self.assertEqual(self.link.decide("completed",URL,stamp=9),"answer1")
        self.link.enqueue(("v",(9,JPEG)))
        self.assertIsNone(self.link.video)
        self.link.enqueue(("end",None))
        self.assertEqual(self.link.decide("completed",URL),"answer2")
        self.link.close()
        events = self.proc.stderr.read().decode().splitlines()
        self.assertEqual(events[:5], ["session.update","input_audio_buffer.append",
            "input_audio_buffer.commit","conversation.item.create","response.create"])
        self.assertEqual(events.count("conversation.item.delete"),3)
        self.assertEqual(events.count("session.update"),1)
        self.assertEqual(events.count("response.create"),2)

    def test_targeted_cancel_keeps_connection_and_discards_late_completion(self):
        retired=threading.Event()
        def old():
            try:
                self.link.decide("hold",URL,epoch=0)
            except ValueError:
                retired.set()
        threading.Thread(target=old,daemon=True).start()
        for _ in range(3):
            event=self.proc.stderr.readline()
        self.assertEqual(event,b"response.create\n")
        self.link.supersede()
        self.assertTrue(retired.wait(2))
        with self.assertRaises(ValueError):
            self.link.decide("old",URL,epoch=0)
        self.assertEqual(self.link.decide("completed",URL,epoch=1),"answer2")
        self.assertFalse(self.link.closed.is_set())
        self.assertEqual(self.proc.stderr.readline(),b"response.cancel\n")

    def test_incomplete_is_not_action(self):
        with self.assertRaises(ValueError):
            self.link.decide("incomplete",URL)
        self.assertTrue(self.link.closed.is_set())

    def test_foreign_response_never_binds(self):
        with self.assertRaises(ValueError):
            self.link.decide("unknown",URL)
        self.assertTrue(self.link.closed.is_set())

    def test_unacknowledged_cancellation_closes_session(self):
        from time import monotonic
        from airstep.realtime import Decision
        self.assertTrue(self.link.ready.wait(2))
        with self.link.cv:
            self.link.waiting = Decision("stale",URL)
            self.link.waiting.cancelled = monotonic()-4
            self.link.cv.notify_all()
        self.assertTrue(self.link.closed.wait(2))
        with self.assertRaises(ValueError):
            self.link.decide("completed",URL)

    def test_close_while_pending(self):
        errors = queue.Queue()
        def ask():
            try:
                self.link.decide("hold",URL)
            except ValueError as exc:
                errors.put(exc)
        threading.Thread(target=ask, daemon=True).start()
        self.assertTrue(self.link.ready.wait(2))
        for _ in range(3):
            event = self.proc.stderr.readline()
        self.assertEqual(event,b"response.create\n")
        self.link.close()
        self.assertIsInstance(errors.get(timeout=2), ValueError)


class DecisionTest(unittest.TestCase):
    def model(self, action, value):
        class Model:
            name = "fixture"
            images = True

            def complete(self, payload):
                detail = json.loads(payload["messages"][-1]["content"][0]["text"])
                return json.dumps(dict(action=action,value=value,evidence="fixture",verified=bool(detail["executed"])))
        return Model()

    def test_takeover_blocks_replay_and_submit(self):
        for step,action,value in [("open 7","open","browser"),("scroll 2","scroll","2"),
                                  ("type hello","enter","")]:
            turn=Computer(self.model(action,value),"助手 hello","Darwin")
            turn.resume([step])
            with self.assertRaises(ValueError):
                turn.decide(JPEG,focus="address")

    def test_partial_is_never_a_general_input(self):
        for action in ("type","click","website","key","enter","trash","wait","done","stop"):
            turn = Computer(self.model(action,""), "助手，打开浏览器","Darwin")
            self.assertEqual(turn.decide(JPEG,partial=True), {"step":"wait -"})
            self.assertFalse(turn.history)

    def test_early_step_cannot_be_rewritten(self):
        turn = Computer(self.model("open","browser"),"助手打开浏览器","Darwin")
        self.assertEqual(turn.decide(JPEG,partial=True),{"step":"open 7"})
        for changed in ("助手打开下载","助手打开浏览器密码","助手打开浏览器\n"):
            with self.assertRaises(ValueError):
                turn.finish_goal(changed)
        turn.finish_goal("助手打开浏览器搜索新闻")
        with self.assertRaises(ValueError):
            turn.finish_goal("助手打开浏览器搜索新闻一次")
        with self.assertRaises(ValueError):
            turn.decide("/9gC/9k=")


CODEX_PEER = """
import json,sys
thread = 0
for line in sys.stdin:
    msg=json.loads(line)
    if msg["method"]=="initialized": continue
    method,p=msg["method"],msg["params"]
    result={}
    if method=="model/list":
        result={"data":[{"model":"test-vision","isDefault":True}]}
    if method=="thread/start":
        assert p["sandbox"]=="read-only" and p["ephemeral"] and p["model"]=="test-vision"
        thread+=1
        result={"thread":{"id":str(thread)}}
    if method=="turn/start":
        assert p["effort"]=="none" and p["threadId"]==str(thread)
        assert [i["type"] for i in p["input"]]==["text","image"]
        if p["input"][0]["text"]=="stall before id":
            print(json.dumps(dict(method="item/started",params={})))
            continue
        result={"turn":{"id":str(msg["id"])}}
    print(json.dumps(dict(id=msg["id"],result=result)))
    if method=="turn/start":
        turn=result["turn"]["id"]
        if p["input"][0]["text"]=="interrupt me": continue
        item=dict(type="agentMessage",text=str(thread))
        print(json.dumps(dict(method="item/completed",params=dict(threadId=str(thread),turnId=turn,item=item))))
        print(json.dumps(dict(method="turn/completed",params=dict(threadId=str(thread),turn=dict(id=turn,status="completed")))))
    if method=="turn/interrupt":
        assert p["turnId"]==turn
        print(json.dumps(dict(method="turn/completed",params=dict(threadId=str(thread),turn=dict(id=turn,status="interrupted")))))
"""


class CodexTest(unittest.TestCase):
    def test_revision_before_turn_id_releases_model(self):
        from unittest.mock import patch
        from airstep.codex_session import CodexSession
        child = subprocess.Popen([sys.executable,"-u","-c",CODEX_PEER],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
        with patch("subprocess.run") as listing, patch("subprocess.Popen",return_value=child):
            listing.return_value.stdout = b'[]'
            link = CodexSession("synthetic","",{})
        started=threading.Event()
        cancelled=threading.Event()
        original=link._next
        def read(**kwargs):
            event=original(**kwargs)
            if event.get("method")=="item/started":
                started.set()
            return event
        def request():
            try:
                link.decide(object(),"fixture","stall before id",URL)
            except InterruptedError:
                cancelled.set()
        try:
            link._next=read
            threading.Thread(target=request,daemon=True).start()
            self.assertTrue(started.wait(2))
            link.interrupt()
            self.assertTrue(cancelled.wait(1))
            self.assertTrue(link.closed.is_set())
        finally:
            link.close()
            child.wait(timeout=3)

    def test_warm_session_per_task(self):
        from unittest.mock import patch
        from airstep.codex_session import CodexSession
        child = subprocess.Popen([sys.executable,"-u","-c",CODEX_PEER],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
        with patch("subprocess.run") as listing, patch("subprocess.Popen",return_value=child) as launch:
            listing.return_value.stdout = b'[{"name":"example"}]'
            link = CodexSession("synthetic","",{})
            self.assertIn("mcp_servers.example.enabled=false", launch.call_args.args[0])
        try:
            first=object()
            link.prepare("fixture")
            self.assertEqual(link.decide(first,"fixture","step 1",URL),"1")
            self.assertEqual(link.decide(first,"fixture","step 2",URL),"1")
            self.assertEqual(link.decide(object(),"fixture","new task",URL),"2")
            done=threading.Event()
            def interruptible():
                try:
                    link.decide(object(),"fixture","interrupt me",URL)
                except InterruptedError:
                    done.set()
            threading.Thread(target=interruptible,daemon=True).start()
            for _ in range(100):
                if link.active: break
                done.wait(.01)
            self.assertTrue(link.active)
            link.interrupt()
            self.assertTrue(done.wait(2))
            self.assertEqual(link.decide(object(),"fixture","replacement",URL),"4")
            self.assertIsNone(child.poll())
        finally:
            link.close()
            child.wait(timeout=3)
