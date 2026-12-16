"""Mac fixture only. Synthetic images, scripted responses, no sensor, input or external provider."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import re
import subprocess
import threading


class Fixture(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True
    calls = 0

    def log_message(self, *args):
        pass

    def do_POST(self):
        assert self.path == "/v1/chat/completions"
        data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        content = data["messages"][-1]["content"]
        goal = json.loads(content[0]["text"])
        assert goal["partial"] == (Fixture.calls==0)
        assert goal["goal"] == ("打开浏览器" if Fixture.calls==0 else "打开浏览器，给我搜索太空新闻")
        assert all(i["image_url"]["url"].startswith("data:image/jpeg;base64,/9j/") for i in content[1:])
        prior = [["open","browser"],["location",""],["type","太空新闻"],["enter",""]]
        stage = Fixture.calls % 5
        assert goal["executed"] == prior[:stage]
        assert len(content)==(3 if stage else 2)
        if stage:
            assert content[1]!=content[2]
        if stage in (2,3):
            assert goal["focus"]=="address"
        action, value = (prior+[["done",""]])[stage]
        answer = dict(action=action,value=value,evidence="测试画面",verified=bool(stage))
        Fixture.calls += 1
        body = json.dumps({"choices":[{"message":{"content":json.dumps(answer)}}]}).encode()
        self.send_response(200)
        self.send_header("Content-Length",str(len(body)))
        self.end_headers()
        self.wfile.write(body)


if __name__=="__main__":
    with ThreadingHTTPServer(("127.0.0.1",0),Fixture) as server:
        threading.Thread(target=server.serve_forever,daemon=True).start()
        try:
            result = subprocess.run(["desktop/local.sh","run","--offline","--locked","--release","--target-dir","../build/rust/fixture","--features",
                "native-test","--","--no-mic","--no-screen","--model-port",str(server.server_port),"--model","fixture"],
                text=True,stdout=subprocess.PIPE,timeout=60,check=True)
        finally:
            server.shutdown()
        assert Fixture.calls==100
        print(result.stdout)
        for metric in ("to_dispatch","to_verdict"):
            values = sorted(map(float,re.findall(metric+r"=([0-9.]+)",result.stdout)))
            assert len(values)==20
            print(metric,"n=20 p50=",values[9],"p95=",values[18],"ms")
