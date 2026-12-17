"""Offline timing probes for the actual schedulers with scripted stdio peers.

No real model, credential, network, desktop access or device input. Measures
process/protocol overhead, not inference, recognition or time to a correct click.
"""
import base64
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import threading
from time import monotonic
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tests.test_stream import PEER, CODEX_PEER
from airstep.realtime import Stream
from airstep.codex_session import CodexSession

SPAWN = subprocess.Popen
IMAGE = base64.b64encode(b"\xff\xd8"+bytes(90000)+b"\xff\xd9").decode()
URL = "data:image/jpeg;base64," + IMAGE
N = 30


def child(script):
    return SPAWN([sys.executable,"-u","-c",script],env={},stdin=subprocess.PIPE,
                 stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)


def report(label, values):
    values = sorted(values)
    assert len(values)==N
    print(f"{label} n={N} p50={values[14]*1000:.2f} p95={values[28]*1000:.2f} ms",flush=True)


class Probe(Stream):
    def __init__(self):
        self.frame_sent=threading.Event()
        self.frames_sent=self.cancels=self.decisions=0
        super().__init__(child(PEER))

    def _send(self, event):
        super()._send(event)
        if event["type"]=="conversation.item.create" and len(event["item"]["content"])==1:
            self.frames_sent+=1
            self.frame_sent.set()
        if event["type"]=="response.cancel":
            self.cancels+=1
        if event["type"]=="response.create":
            self.decisions+=1


def realtime(mode, warm):
    timings=[]
    with ThreadPoolExecutor(max_workers=1) as worker:
        for _ in range(N):
            start=monotonic()
            link=Probe()
            try:
                if warm:
                    assert link.ready.wait(3) and not link.closed.is_set()
                    start=monotonic()
                if mode!="decision":
                    link.enqueue(("v",(1,IMAGE)))
                    assert link.frame_sent.wait(3)
                if mode=="revise":
                    pending=worker.submit(link.decide,"hold",URL,stamp=2)
                    with link.cv:
                        assert link.cv.wait_for(lambda:link.waiting and link.waiting.response_id,timeout=3)
                        for stamp in range(3,33):
                            link.enqueue(("v",(stamp,IMAGE)))
                        assert link.video[1]==32
                        link.supersede()
                        assert link.video is None
                    assert isinstance(pending.exception(timeout=3),ValueError)
                expected = 2 if mode=="revise" else 1
                assert link.decide("completed",URL,stamp=33)=="answer"+str(expected)
                timings.append(monotonic()-start)
                assert link.decisions==expected and link.cancels==expected-1
                assert link.frames_sent==int(mode!="decision")
            finally:
                link.close()
                link.proc.wait(timeout=3)
    report(f"Realtime fixture {mode} {'ready' if warm else 'cold'}",timings)


def codex(warm):
    times=[]
    with patch("subprocess.run") as run, patch("subprocess.Popen",side_effect=lambda *a,**kw:child(CODEX_PEER)):
        run.return_value.stdout=b"[]"
        for _ in range(N):
            start=monotonic()
            link=CodexSession("fixture","",{})
            try:
                if warm:
                    link.prepare("fixture")
                    start=monotonic()
                assert link.decide(object(),"fixture","test",URL)=="1"
                times.append(monotonic()-start)
            finally:
                link.close()
                link.proc.wait(timeout=3)
    report("Codex fixture "+("prepared" if warm else "cold"),times)


if __name__=="__main__":
    for ready in (False,True):
        for mode in ("decision","changed","revise"):
            realtime(mode,ready)
        codex(ready)
