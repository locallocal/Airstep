"""Offline GPT-Live protocol and control checks. No capture, keychain or network."""
import json
import os
import subprocess
import sys
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from unittest.mock import Mock, patch

from airstep.computer import Computer
from airstep.gpt_live import GPTLive, MODEL, PLANNER, setup, output_text
from airstep.server import Server
from tests.test_computer import frame, proposal
from tests.test_live_models import PCM

OFFER = "m=audio 9\nm=video 9\na=rtpmap:99 H264/90000\nm=application 9"
ANSWER = dict(transport=dict(type="webrtc",sdp="answer"),session=dict(id="session1"))
PEER = """
import json,sys
def emit(kind,**args):
    print(json.dumps(dict(type=kind,**args)))
def read():
    line=input()
    assert "offline-key" not in line
    return json.loads(line)
mode=sys.argv[1]
emit("offer",sdp=sys.argv[2])
assert read()==dict(type="answer",sdp="answer")
emit("session.started",session=dict(id="wrong" if mode=="wrong" else "session1"))
assert read()==dict(type="pcm",data=sys.argv[3])
assert read()["type"]=="jpeg"
emit("session.input_transcript.delta",delta="voice")
if mode!="wait":
    emit("session.delegation.created",delegation=dict(target=mode,id="work1"))
while True:
    item=read()
    if item["type"]=="event":
        e=item["event"]
        if e["type"]=="session.close":
            emit("session.closed")
            break
        assert e["type"]=="session.thinking.append" and e["delegation_id"]=="work1" and e["content"]==""
    else:
        assert item["type"]=="jpeg"
"""


def reply(data,status=200):
    return Mock(status=status,will_close=True,read=Mock(return_value=json.dumps(data).encode()))


def result(action, *args):
    part=dict(type="output_text",text=json.dumps(proposal(action,*args)))
    return reply(dict(status="completed",output=[dict(type="message",content=[part])]))


class LiveTests(unittest.TestCase):
    def setUp(self):
        for ctx in (patch("airstep.realtime.sys.platform","darwin"),
                    patch.dict(os.environ,{"AIRSTEP_VISION":"fixture","OPENAI_API_KEY":""})):
            ctx.start()
            self.addCleanup(ctx.stop)
        http=patch("airstep.gpt_live.http.client.HTTPSConnection")
        self.connection=http.start()
        self.addCleanup(http.stop)
        self.http=self.connection.return_value
        self.http.getresponse.side_effect=[reply(ANSWER,201),result("open","browser"),result("done","",True)]

    def begin(self, mode="client"):
        model=GPTLive(credential="offline-key")
        proc=subprocess.Popen([sys.executable,"-u","-c",PEER,mode,OFFER,PCM],stdin=-1,stdout=-1)
        self.addCleanup(proc.wait,3)
        self.addCleanup(model.close)
        with patch("airstep.gpt_live.subprocess.Popen",return_value=proc) as spawn:
            model.media("begin")
            self.assertEqual(spawn.call_args.args[0],["fixture","--live-peer-stdio"])
            self.assertEqual(spawn.call_args.kwargs["env"],{})
        model.media("a:"+PCM)
        return model

    def test_authorization_and_preflight(self):
        with Server(native=True) as server, patch("subprocess.Popen") as spawn:
            data=dict(provider="openai-live",model=MODEL,modelPort=None,sttPort=None,sttName="",
                      images=True,consent=True)
            for form,audio in [(data,False),(dict(data,images=False),True),
                               (dict(data,consent=False),True),(dict(data,model="other"),True)]:
                with self.assertRaises(ValueError):
                    server.configure(form,"0",native_audio=audio,preflight=True)
            self.assertEqual(server.configure(data,"0",native_audio=True,preflight=True),"")
            with self.assertRaisesRegex(ValueError,"API Key"):
                server.configure(data,"0",native_audio=True)
            server.configure(data,"0",native_audio=True,credential="offline-key")
            self.assertIsInstance(server.session.model,GPTLive)
            self.assertIsNone(server.session.model.stamp())
            spawn.assert_not_called()
            self.connection.assert_not_called()

    def test_media_decision_verification_and_close(self):
        m=self.begin()
        ticket=m.stamp()
        turn=Computer(m,"打开浏览器","Darwin")
        self.assertEqual(turn.decide(frame(1),ticket=ticket,frame=1),{"step":"open 7"})
        self.assertIn("模型判断",turn.decide(frame(2),ticket=ticket,frame=2)["reply"])
        calls=self.http.request.call_args_list
        self.assertEqual([c.args[1] for c in calls],["/v1/live/sessions","/v1/responses","/v1/responses"])
        for c in calls:
            self.assertEqual(c.args[3]["Authorization"],"Bearer offline-key")
            self.assertNotIn(b"offline-key",c.args[2])
        setup_body,first,last=[json.loads(c.args[2]) for c in calls]
        self.assertEqual(setup_body["session"]["model"],MODEL)
        self.assertEqual(setup_body["session"]["delegation"],{"type":"client"})
        self.assertEqual(setup_body["transport"],{"type":"webrtc","sdp":OFFER})
        self.assertEqual(first["model"],PLANNER)
        self.assertFalse(first["store"])
        content=last["input"][0]["content"]
        task=json.loads(content[0]["text"])
        self.assertEqual((task["goal"],task["liveTranscriptHint"]),("打开浏览器","voice"))
        self.assertEqual([part["image_url"].split(",")[1] for part in content[1:]],[frame(1),frame(2)])
        m.media("end")
        self.assertIsNone(m.stamp())
        self.assertTrue(ticket[0].closed.wait(3))
        self.assertIsNone(ticket[0].previous)

    def test_wrong_session_or_delegation(self):
        for mode in ("wrong","responses"):
            self.http.getresponse.side_effect=[reply(ANSWER,201)]
            m=self.begin(mode)
            with self.assertRaisesRegex(ValueError,"GPT-Live"):
                Computer(m,"打开浏览器","Darwin").decide(frame(1),ticket=m.stamp())
        self.assertEqual(self.http.request.call_count,2)

    def test_stop_while_waiting_for_delegation(self):
        m=self.begin("wait")
        stream,epoch=m.stamp()
        self.assertTrue(stream.ready.wait(3))
        with ThreadPoolExecutor(1) as pool:
            job=pool.submit(Computer(m,"打开浏览器","Darwin").decide,frame(1),ticket=(stream,epoch),frame=1)
            with stream.cv:
                self.assertTrue(stream.cv.wait_for(lambda:stream.authority==1,timeout=3))
            m.cancel()
            with self.assertRaises(ValueError):
                job.result(2)
        self.assertEqual(self.http.request.call_count,1)

    def test_missing_delegation_does_not_start_planner(self):
        m=self.begin("wait")
        stream,epoch=m.stamp()
        self.assertTrue(stream.ready.wait(3))
        with patch.object(stream.cv,"wait_for",return_value=False):
            with self.assertRaisesRegex(ValueError,"未收到语音委托"):
                Computer(m,"打开浏览器","Darwin").decide(frame(1),ticket=(stream,epoch))
        self.assertEqual(self.http.request.call_count,1)

    def test_late_planner_response_after_revision(self):
        m=self.begin()
        old=m.stamp()
        started,release=threading.Event(),threading.Event()
        def read(limit):
            started.set()
            release.wait(4)
            return result("open","browser").read(limit)
        delayed=Mock(status=200,will_close=True,read=read)
        self.http.getresponse.side_effect=[reply(ANSWER,201),delayed,result("stop")]
        with ThreadPoolExecutor(1) as pool:
            job=pool.submit(Computer(m,"打开浏览器","Darwin").decide,frame(1),ticket=old,frame=1)
            self.assertTrue(started.wait(3))
            m.supersede()
            release.set()
            with self.assertRaisesRegex(ValueError,"取消"):
                job.result(2)
        self.assertIsNone(old[0].previous)
        revised=Computer(m,"不要打开浏览器","Darwin")
        self.assertIn("reply",revised.decide(frame(2),ticket=m.stamp(),frame=2))
        self.assertEqual(len(json.loads(self.http.request.call_args.args[2])["input"][0]["content"]),2)

    def test_auth_failure_sanitized_no_retry(self):
        self.http.getresponse.side_effect=[reply({"error":"PRIVATE"},403)]
        m=self.begin()
        with self.assertRaisesRegex(ValueError,"HTTP 403") as error:
            Computer(m,"打开浏览器","Darwin").decide(frame(1),ticket=m.stamp())
        self.assertNotIn("PRIVATE",str(error.exception))
        self.assertEqual(self.http.request.call_count,1)

    def test_require_video_and_complete_decision(self):
        with self.assertRaises(ValueError):
            setup(OFFER.replace("H264","VP8"))
        for data in (dict(status="incomplete"),dict(status="completed",output=[
                dict(type="message",content=[dict(type="refusal")])])):
            with self.assertRaises(ValueError):
                output_text(data)
