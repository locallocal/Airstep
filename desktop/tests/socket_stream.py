"""Test Foundation framing and reuse with a local peer, no remote service or key."""
import base64
import hashlib
import json
import os
import socketserver
import subprocess
import sys
import threading
import tempfile
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from airstep.realtime import Stream


class Peer(socketserver.StreamRequestHandler):
    def send(self, **kwargs):
        body = json.dumps(kwargs).encode()
        self.wfile.write(b"\x81\x7e"+len(body).to_bytes(2,"big")+body)

    def handle(self):
        self.server.connections += 1
        headers = {}
        self.rfile.readline()
        while True:
            line = self.rfile.readline().strip()
            if not line:
                break
            key, val = line.split(b":",1)
            headers[key.lower()] = val.strip()
        assert b"authorization" not in headers
        key = headers[b"sec-websocket-key"]+b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        accept = base64.b64encode(hashlib.sha1(key).digest())
        self.wfile.write(b"HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\n"
                         b"Upgrade: websocket\r\nSec-WebSocket-Accept: "+accept+b"\r\n\r\n")
        body = bytearray()
        while True:
            head = self.rfile.read(2)
            if not head or head[0]&15==8:
                return
            size = head[1]&127
            if size>=126:
                size = int.from_bytes(self.rfile.read(2 if size==126 else 8),"big")
            assert head[1]&128 and size<=3000000
            mask = self.rfile.read(4)
            body.extend(b^mask[i%4] for i,b in enumerate(self.rfile.read(size)))
            if not head[0]&128:
                continue
            data = json.loads(body)
            body.clear()
            kind = data["type"]
            self.server.events.append(kind)
            if kind=="session.update":
                self.send(type="session.updated",session=data["session"])
            if kind=="conversation.item.create":
                self.server.image.set()
            if kind=="response.create":
                rid="test"+str(len(self.server.events))
                self.send(type="response.created",response=dict(id=rid,metadata=data["response"]["metadata"]))
                part = dict(type="output_text",text="synthetic response")
                self.send(type="response.done",response=dict(id=rid,status="completed",output=[
                    dict(type="message",id="synthetic",content=[part])]))


if __name__=="__main__":
    with tempfile.TemporaryDirectory(dir="build") as tmp, socketserver.TCPServer(("127.0.0.1",0),Peer) as server:
        exe = str(Path(tmp)/"socket")
        subprocess.run(["clang","-fobjc-arc","-framework","Foundation","desktop/tests/socket.m","-o",exe],check=True)
        server.connections, server.events = 0, []
        server.image=threading.Event()
        threading.Thread(target=server.serve_forever,daemon=True).start()
        proc = subprocess.Popen([exe,str(server.server_address[1])],stdin=subprocess.PIPE,stdout=subprocess.PIPE,env={})
        stream = Stream(proc)
        try:
            jpeg = base64.b64encode(b"\xff\xd8"+os.urandom(90000)+b"\xff\xd9").decode()
            assert stream.ready.wait(4) and not stream.closed.is_set()
            stream.enqueue(("a",base64.b64encode(bytes(4800)).decode()))
            stream.enqueue(("v",jpeg))
            assert server.image.wait(3)
            for n in range(2):
                assert stream.decide("synthetic","data:image/jpeg;base64,"+jpeg)=="synthetic response"
            assert server.connections==1 and server.events.count("conversation.item.create")==3
            assert server.events.count("input_audio_buffer.append")==server.events.count("input_audio_buffer.commit")==1
            print("PASS Foundation WebSocket · loopback · PCM + 3 image payloads + 2 responses on one connection")
        finally:
            stream.close()
            proc.wait(timeout=3)
            server.shutdown()
