"""Native live adapters with synthetic data and offline subprocess peers."""
import base64
import json
import os
import subprocess
import sys
import unittest
from unittest.mock import patch

from airstep.computer import Computer
from airstep.gemini_live import GeminiLive

JPEG = "/9gB/9k="
PCM = base64.b64encode(bytes(4800)).decode()

GOOGLE = """
import json,sys
assert sys.stdin.readline().strip()=="offline"
n=0
active=False
audio=False
for line in sys.stdin:
    event=json.loads(line)
    if "setup" in event:
        s=event["setup"]
        assert s["model"]=="models/gemini-live-1"
        assert s["tools"][0]["functionDeclarations"][0]["behavior"]=="BLOCKING"
        assert s["realtimeInputConfig"]["automaticActivityDetection"]["disabled"]
        print('{"setupComplete":{}}')
    if "realtimeInput" in event:
        d=event["realtimeInput"]
        if "activityStart" in d:
            assert not active
            active=True
        assert active
        if "audio" in d:
            audio=True
            assert d["audio"]["mimeType"]=="audio/pcm;rate=24000"
        if "video" in d:
            assert d["video"]["mimeType"]=="image/jpeg"
            jpg=d["video"]["data"]
        if "text" in d:
            info=json.loads(d["text"])
            goal=info["goal"]
        if "activityEnd" in d:
            assert jpg and audio
            active=False
            n+=1
            response=dict(action="open" if n==1 else "done",value="browser" if n==1 else "",
                          evidence="fixture",verified=n>1,request=info["request"])
            if goal=="wrong": response["request"]="stale"
            if goal=="unsafe": response.update(action="shell",value="run")
            call=dict(id=str(n),name="propose_step",args=response)
            calls=[call,call] if goal=="two" else [call]
            print(json.dumps({"serverContent":{"modelTurn":{"parts":[{"inlineData":{"data":"AAAA"}}]}}}))
            if goal!="missing":
                print(json.dumps(dict(toolCall=dict(functionCalls=calls))))
            else:
                print('{"serverContent":{"turnComplete":true}}')
    if "toolResponse" in event:
        receipt,=event["toolResponse"]["functionResponses"]
        assert receipt["id"]==str(n) and receipt["name"]=="propose_step"
        if goal=="cancel": print('{"toolCallCancellation":{"ids":["1"]}}')
        if goal=="interrupt": print('{"serverContent":{"interrupted":true}}')
        print('{"serverContent":{"turnComplete":true}}')
"""


class LiveTest(unittest.TestCase):
    def setUp(self):
        platform = patch("airstep.realtime.sys.platform","darwin")
        env = patch.dict(os.environ,{"AIRSTEP_VISION":"fixture","GEMINI_API_KEY":"","OPENAI_API_KEY":"other"})
        for ctx in (platform,env):
            ctx.start()
            self.addCleanup(ctx.stop)

    def begin(self, model, script, *args):
        child = subprocess.Popen([sys.executable,"-u","-c",script,*args],
                                 stdin=subprocess.PIPE,stdout=subprocess.PIPE)
        self.addCleanup(child.wait,3)
        self.addCleanup(model.close)
        with patch("airstep.realtime.subprocess.Popen",return_value=child) as spawn:
            model.media("begin")
            self.assertEqual(spawn.call_args.args[0],["fixture",model.helper])
            self.assertEqual(spawn.call_args.kwargs["env"],{})
        model.media("a:"+PCM)
        return model

    def test_google_two_steps(self):
        with self.assertRaisesRegex(ValueError,"Gemini"):
            GeminiLive()
        m=self.begin(GeminiLive(credential="offline"),GOOGLE)
        ticket=m.stamp()
        c=Computer(m,"打开浏览器","Darwin")
        self.assertEqual(c.decide(JPEG,ticket=ticket,frame=1)["step"],"open 7")
        self.assertIn("fixture",c.decide("/9gC/9k=",ticket=ticket,frame=2)["reply"])
        m.media("end")
        self.assertIsNone(m.stamp())
        self.assertTrue(ticket[0].closed.wait(2))

    def test_google_rejects_bad_calls(self):
        for goal in ("wrong","two","missing","interrupt","cancel","unsafe"):
            with self.subTest(goal=goal):
                m=self.begin(GeminiLive(credential="offline"),GOOGLE)
                with self.assertRaises(ValueError):
                    Computer(m,goal,"Darwin").decide(JPEG,ticket=m.stamp())
                m.cancel()

    def test_revise_does_not_reuse_old_ticket(self):
        m=self.begin(GeminiLive(credential="offline"),GOOGLE)
        ticket=m.stamp()
        with patch.object(m,"media") as media:
            m.supersede()
            media.assert_called_once_with("begin")
        self.assertTrue(ticket[0].closed.wait(2))
        with self.assertRaises(ValueError):
            Computer(m,"old","Darwin").decide(JPEG,ticket=ticket)

    def adapter(self, kind, fault=""):
        from pathlib import Path
        from airstep.live_models import live_model
        model = live_model(kind,"ws-fixture",19999 if kind.startswith("minicpm-") else None,
                           None if kind.startswith("minicpm-") else "offline",False)
        return self.begin(model,Path(__file__).with_name("live_peer.py").read_text(),kind,fault)

    def test_each_multimodal_session(self):
        for kind in ("gemini-duplex","doubao-live","qwen-live","minicpm-video","minicpm-live"):
            with self.subTest(kind=kind):
                model=self.adapter(kind)
                c=Computer(model,"打开浏览器","Darwin")
                ticket=model.stamp()
                self.assertEqual(c.decide(JPEG,ticket=ticket,frame=1)["step"],"open 7")
                if kind=="minicpm-video":
                    old=ticket
                    from pathlib import Path
                    path=Path(__file__).with_name("live_peer.py")
                    child=subprocess.Popen([sys.executable,"-u",str(path),kind,""],
                                           stdin=subprocess.PIPE,stdout=subprocess.PIPE)
                    self.addCleanup(child.wait,3)
                    self.addCleanup(model.close)
                    with patch("airstep.realtime.subprocess.Popen",return_value=child):
                        ticket=model.stamp()
                    self.assertTrue(old[0].closed.is_set())
                self.assertIn("fixture",c.decide("/9gC/9k=",ticket=ticket,frame=2)["reply"])
                model.media("end")
                self.assertTrue(ticket[0].closed.wait(2))

    def test_each_rejects_foreign_token_and_duplex_interrupt(self):
        for kind in ("gemini-duplex","doubao-live","qwen-live","minicpm-video","minicpm-live"):
            for fault in (["wrong","cancel"] if kind in ("gemini-duplex","doubao-live") else ["wrong"]):
                with self.subTest(kind=kind,fault=fault):
                    model=self.adapter(kind,fault)
                    with self.assertRaises(ValueError):
                        Computer(model,"打开浏览器","Darwin").decide(JPEG,ticket=model.stamp())
                    model.cancel()

    def test_permissions_and_scope(self):
        from airstep.server import Server
        with Server(native=True) as server, patch("airstep.realtime.subprocess.Popen") as spawn:
            for kind in ("gemini-live","gemini-duplex","doubao-live","qwen-live","minicpm-video","minicpm-live"):
                settings=dict(provider=kind,model="ws-fixture",images=True,consent=True,
                              modelPort=19999 if kind.startswith("minicpm-") else None,sttPort=None,sttName="")
                for disabled in ("consent","images","audio"):
                    with self.assertRaises(ValueError):
                        server.configure(dict(settings,**{disabled:False} if disabled!="audio" else {}),"0",
                                         native_audio=disabled!="audio",preflight=True)
            for port in (-1,0,65536,True):
                with self.assertRaises(ValueError):
                    server.configure(dict(settings,modelPort=port),"0",native_audio=True)
            settings.update(provider="qwen-live",modelPort=None)
            scopes=[]
            for workspace in ("ws-one","ws-two"):
                scopes.append(server.configure(dict(settings,model=workspace),"0",native_audio=True,preflight=True))
            self.assertNotEqual(*scopes)
            for workspace in ("","example.org","ws/x","user@evil","-ws","ws-"):
                with self.assertRaises(ValueError):
                    server.configure(dict(settings,model=workspace),"0",native_audio=True,preflight=True)
            server.configure(settings,"0",native_audio=True,credential="offline")
            self.assertNotIn("offline",str(server.info))
            spawn.assert_not_called()

    def test_stop_unblocks_pending_decision_without_transport_reply(self):
        import threading
        from airstep.live_models import live_model
        script = "import sys\nfor line in sys.stdin: pass"
        for kind in ("gemini-live","gemini-duplex","doubao-live","qwen-live","minicpm-live","minicpm-video"):
            with self.subTest(kind=kind):
                local=kind.startswith("minicpm-")
                m=live_model(kind,"ws-fixture",19999 if local else None,None if local else "offline",False)
                self.begin(m,script)
                ticket=m.stamp()
                stream=ticket[0]
                errors=[]
                def run():
                    try:
                        Computer(m,"助手打开浏览器","Darwin").decide(JPEG,ticket=ticket)
                    except ValueError as e:
                        errors.append(e)
                t=threading.Thread(target=run,daemon=True)
                t.start()
                with stream.cv:
                    self.assertTrue(stream.cv.wait_for(lambda: bool(stream.ordered) and
                                    stream.ordered[-1][0]=="ask",timeout=2))
                m.cancel()
                t.join(2)
                self.assertFalse(t.is_alive())
                self.assertEqual(len(errors),1)
                self.assertTrue(stream.closed.is_set())
                self.assertIsNone(m.stamp())
