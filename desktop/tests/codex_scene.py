"""Explicit opt-in only. Uses a real Codex account on synthetic screens, no desktop or driver."""
import base64
import json
import subprocess
import sys
import time

if __name__=="__main__":
    if sys.argv[1:] != ["--use-existing-codex"]:
        raise SystemExit("This check sends synthetic frames to Codex and may consume quota.")
    subprocess.run(["clang","-fobjc-arc","-framework","AppKit","desktop/tests/scene.m","-o","build/scene"],check=True)
    service = subprocess.Popen([sys.executable,"-B","-u","-m","airstep","--desktop-pipe","--provider","codex",
                                "--allow-images"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
    try:
        assert service.stdout.readline().strip()=="ready\t0\t0:codex+vision"
        print("media\t0\twarm", file=service.stdin, flush=True)
        goal = "打开浏览器，给我搜索太空新闻"
        # Each response changes the fixture, never an actual OS window.
        scene = "focused"
        for i in range(1,6):
            frame = base64.b64encode(subprocess.check_output(["build/scene",scene])).decode()
            focus = "address" if scene in ("typed","focused") else "unknown"
            data = json.dumps(dict(goal=goal if i==1 else "",focus=focus,jpeg=frame))
            start = time.monotonic()
            print(f"observe\t{i}\t0:{data}",file=service.stdin,flush=True)
            kind, number, action = service.stdout.readline().rstrip().split("\t",2)
            assert number==str(i)
            print(scene, kind, action, round(time.monotonic()-start,3), "s", flush=True)
            if kind=="result":
                assert scene=="results" and action.startswith("模型判断"), "model did not verify"
                break
            assert kind=="step"
            if action=="open 7":
                scene="browser"
            elif action=="location" and scene!="focused":
                scene="focused"
            elif action=="type 太空新闻" and scene=="focused":
                scene="typed"
            elif action=="enter" and scene=="typed":
                scene="results"
            else:
                raise AssertionError("unexpected or unsupported action")
        else:
            raise AssertionError("no verdict")
    finally:
        print("quit",file=service.stdin,flush=True)
        service.wait(timeout=5)
