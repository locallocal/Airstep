"""Only synthetic keys and a fake HTTP client. No OS credential-store access."""
import io
import json
import os
import unittest
from unittest.mock import patch

from airstep.desktop_pipe import DesktopPipe
from airstep.server import Server


class NativeKeyTests(unittest.TestCase):
    def setUp(self):
        self.app=Server(native=True)
        self.addCleanup(self.app.server_close)
        self.output=io.StringIO()
        self.pipe=DesktopPipe(self.app,self.output)
        self.app.desktop_pipe=self.pipe

    def test_preflight_and_reuse_without_environment_or_ui_echo(self):
        key="synthetic-native-key"
        form="0|openai|test-vision||||1|1|0"
        with patch.dict(os.environ,OPENAI_API_KEY="different-environment-key"):
            self.pipe.dispatch("prepare\t"+form)
            self.assertIn("prepared",self.output.getvalue())
            self.assertEqual(self.app.info["profile"],0)
            self.assertIsNone(self.app.session.model)
            self.pipe.dispatch("configure\t"+form+"\t"+key)
            self.pipe.dispatch("settings")
            self.assertIn("saved",self.output.getvalue())
            self.assertNotIn(key,self.output.getvalue()+str(self.app.info))
            self.assertEqual(os.getenv("OPENAI_API_KEY"),"different-environment-key")
            with patch("airstep.connections.http.client.HTTPSConnection") as http:
                response=http.return_value.getresponse.return_value
                response.status=200
                response.read.return_value=json.dumps({"choices":[{"message":{"content":"result"}}]}).encode()
                self.app.session.model.complete({"model":"test-vision","messages":[]})
                _,_,body,headers=http.return_value.request.call_args.args
                self.assertEqual(headers["Authorization"],"Bearer "+key)
                self.assertNotIn(key.encode(),body)

    def test_invalid_never_activates_or_echoes(self):
        for value in ["prepare\t0|openai|bad name||||1|1|0",
                      "prepare\t0|openai|model||||1|0|0",
                      "prepare\t5|openai|model||||1|1|0",
                      "configure\t0|local|||||0|0|0\tsynthetic-key",
                      "configure\t0|openai|model||||1|1|0\tsynthetic-key\nstop"]:
            self.pipe.dispatch(value)
        self.assertEqual(self.output.getvalue().count("invalid"),5)
        self.assertNotIn("synthetic-key",self.output.getvalue())
        self.assertIsNone(self.app.session.model)

    def test_custom_per_endpoint(self):
        scopes=[]
        for base in ["https://api.example.org/v1","https://api.example.org/v2","https://other.example.org/v1"]:
            with patch.dict(os.environ,AIRSTEP_API_BASE=base):
                self.pipe.dispatch("prepare\t0|custom|vision||||1|1|0")
                scopes.append(self.output.getvalue().strip().rsplit("|",1)[1])
        self.assertEqual(len(set(scopes)),3)
        self.assertTrue(all(len(h)==64 for h in scopes))

    def test_realtime_private_stdin_only(self):
        from airstep.realtime import Realtime
        with patch("airstep.realtime.sys.platform","darwin"), patch.dict(os.environ,AIRSTEP_VISION="fixture"), \
                patch("airstep.realtime.subprocess.Popen") as popen, patch("airstep.realtime.Stream"):
            model=Realtime(credential="dummy-offline-test")
            model.media("begin")
            self.assertNotIn("dummy-offline-test",str(popen.call_args))
            popen.return_value.stdin.write.assert_called_once_with(b"dummy-offline-test\n")
            model.close()
            self.assertIsNone(model._credential)
