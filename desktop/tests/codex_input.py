"""Explicit opt-in: up to three Codex decisions. No capture or OS input."""
import base64
import subprocess
import sys
import time
from airstep.computer import Computer
from airstep.connections import CommandModel

if __name__=="__main__":
    if sys.argv[1:] != ["--use-existing-codex"]:
        raise SystemExit("Requires approval to send synthetic form images to Codex.")
    subprocess.run(["clang","-fobjc-arc","-framework","AppKit","desktop/tests/scene.m","-o","build/input-scene"],check=True)
    model=CommandModel("codex","",True)
    try:
        task=Computer(model,"在 Project name 输入框中输入 Ocean 42","Darwin")
        for i,state in enumerate(("empty","focused","written")):
            image=base64.b64encode(subprocess.check_output(["build/input-scene","form-"+state])).decode()
            start=time.monotonic()
            print("Decision",i+1,flush=True)
            result=task.decide(image,"text" if i else "unknown",input_verified=i>0)
            print(state,round((time.monotonic()-start)*1000),"ms",result,flush=True)
            if i==0:
                step=result.get("step","")
                assert step.startswith("focus ")
                x,y=map(int,step.split()[1].split(","))
                assert 114<=x<=886 and 417<=y<=537
            elif i==1:
                assert result=={"step":"type Ocean 42"}
            else:
                assert result.get("reply","").startswith("模型判断")
        print("PASS three real decisions, synthetic images only")
    finally:
        model.close()
