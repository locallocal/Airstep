"""Mac fixture only. Synthetic images, scripted responses, no sensor, input or external provider."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import argparse
import json
import re
import subprocess
import threading
import time


class Fixture(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True
    calls = 0
    stale = None
    slow = None
    corrected = None
    model_ms = 0

    def log_message(self, *args):
        pass

    def do_POST(self):
        assert self.path == "/v1/chat/completions"
        data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        content = data["messages"][-1]["content"]
        goal = json.loads(content[0]["text"])
        if goal["goal"]=="查看 Orion 和 Atlas 两个全屏应用":
            steps = [("switch","Orion"), ("switch","Atlas"), ("done","")]
            stage = Fixture.calls - 153
            assert 0 <= stage < 3 and goal["executed"] == [list(s) for s in steps[:stage]]
            if stage:
                assert content[1] != content[2]
            Fixture.calls += 1
            return self.answer(*steps[stage], bool(stage))
        if goal["goal"]=="在文本框输入海洋 42":
            stage = Fixture.calls - 150
            steps = [("focus","500,477"), ("type","海洋 42"), ("done","")]
            assert 0 <= stage < len(steps)
            assert goal["executed"] == [list(step) for step in steps[:stage]]
            assert goal["focus"] == ("text" if stage else "unknown")
            assert bool(goal.get("inputVerified")) == bool(stage)
            if not stage and Fixture.stale is None:
                Fixture.stale = content[-1]
                time.sleep(.15)
                return self.answer("focus", "250,250", False)
            if not stage:
                assert content[-1] != Fixture.stale
            else:
                assert (content[1]==content[2]) == (stage==1)
            Fixture.calls += 1
            return self.answer(*steps[stage], bool(stage))
        if goal["goal"]=="打开下载目录":
            assert goal["partial"]
            Fixture.slow=time.monotonic()
            time.sleep(.8)
            return self.answer("open","downloads",False)
        if Fixture.calls==5:
            Fixture.corrected=time.monotonic()
        assert goal["partial"] == (Fixture.calls==0)
        assert goal["goal"] == ("打开浏览器" if Fixture.calls==0 else "打开浏览器，给我搜索太空新闻")
        assert all(i["image_url"]["url"].startswith("data:image/jpeg;base64,/9j/") for i in content[1:])
        prior = [["open","browser"],["location",""],["type","太空新闻"],["enter",""]]
        stage = Fixture.calls % 5
        assert goal["executed"] == prior[:stage]
        assert goal["resumed"]==(Fixture.calls==11)
        assert len(content)==(3 if stage and not goal["resumed"] else 2)
        if stage and not goal["resumed"]:
            assert content[1]!=content[2]
        if stage in (2,3):
            assert goal["focus"]=="address"
        action, value = (prior+[["done",""]])[stage]
        Fixture.calls += 1
        if Fixture.model_ms:
            time.sleep(Fixture.model_ms/1000)
        self.answer(action,value,bool(stage))

    def answer(self,action,value,verified):
        answer = dict(action=action,value=value,evidence="测试画面",verified=verified)
        body = json.dumps({"choices":[{"message":{"content":json.dumps(answer)}}]}).encode()
        self.send_response(200)
        self.send_header("Content-Length",str(len(body)))
        self.end_headers()
        self.wfile.write(body)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model-ms",type=int,default=0,help="Extra delay per valid scripted decision (0–100 ms)")
    Fixture.model_ms=parser.parse_args().model_ms
    if not 0<=Fixture.model_ms<=100:
        parser.error("Use 0–100 ms to stay within the native test watchdog.")
    with ThreadingHTTPServer(("127.0.0.1",0),Fixture) as server:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        try:
            result = subprocess.run(["desktop/local.sh","run","--offline","--locked","--release","--target-dir","../build/rust/fixture","--features",
                "native-test","--","--no-mic","--no-screen","--model-port",str(server.server_port),"--model","fixture"],
                text=True,stdout=subprocess.PIPE,timeout=60,check=True)
        finally:
            server.shutdown()
        assert Fixture.calls==156
        assert 0 < Fixture.corrected-Fixture.slow < .8
        print("Simulated model delay per decision:",Fixture.model_ms,"ms")
        print("revised request arrived", round((Fixture.corrected-Fixture.slow)*1000,2),"ms after old request (held for 800 ms)")
        print(result.stdout)
        for metric in ("to_dispatch","to_verdict"):
            values = sorted(map(float,re.findall(metric+r"=([0-9.]+)",result.stdout)))
            assert len(values)==30
            print(metric,"n=30 p50=",values[14],"p95=",values[28],"ms")
