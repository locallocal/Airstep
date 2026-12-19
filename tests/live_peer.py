"""Synthetic peers shared by stdio and Foundation WebSocket tests."""
import base64
import json
import sys


def peer(kind, fault=""):
    n = 0
    audio = picture = False
    if kind=="qwen-live":
        e = yield {"type":"session.created"}
    elif kind.startswith("minicpm-"):
        e = yield {"type":"session.queue_done"}
    else:
        e = yield None

    def answer(info):
        nonlocal n
        assert picture and audio
        n += 1
        return dict(request="old" if fault=="wrong" else info["request"],
                    action="open" if n==1 else "done",value="browser" if n==1 else "",
                    verified=n>1,evidence="fixture")

    while True:
        t = e.get("type",e.get("event_type"))
        out = None
        if kind=="qwen-live":
            if t=="session.update":
                s = e["session"]
                if "audio" in s:
                    assert s["audio"]["input"]["format"]["sample_rate"]==16000
                    assert s["modalities"]==["text"] and s["turn_detection"] is None
                else:
                    info = json.loads(s["instructions"].splitlines()[-1])
                out = {"type":"session.updated","session":s}
            elif t=="input_audio_buffer.append":
                audio = bool(e["audio"])
            elif t=="input_image_buffer.append":
                assert audio and e["image"].startswith("/9")
                picture = True
            elif t=="input_audio_buffer.commit":
                assert audio and picture
                out = {"type":"input_audio_buffer.committed"}
            elif t=="response.create":
                result = answer(info)
                rid = str(n)
                yield dict(type="response.created",response=dict(id=rid))
                yield dict(type="response.text.done",text=json.dumps(result),response_id=rid)
                out = dict(type="response.done",response=dict(id=rid,status="completed"))
                audio = picture = False
        elif kind=="minicpm-video":
            if t=="session.init":
                info = json.loads(e["payload"]["system_prompt"].splitlines()[-1])
                n = len(info.get("executed",[]))
                out = {"type":"session.created"}
            elif t=="input.append":
                data=e["input"]
                audio=len(base64.b64decode(data["audio"]))==64000
                if not data["force_listen"]:
                    picture=len(data["video_frames"])==n+1
                    reply=json.dumps(answer(info))
                    yield dict(type="response.output.delta",kind="text",text=reply[:5],response_id="one")
                    yield dict(type="response.output.delta",kind="text",text=reply[5:],response_id="one")
                    out=dict(type="response.output.delta",kind="listen")
        elif kind=="minicpm-live":
            if t=="session.init":
                out = {"type":"session.created"}
            elif t=="input.append":
                data = e["input"]
                assert not data["tts"]["enabled"] and not data["enable_thinking"]
                content = data["messages"][-1]["content"]
                if not n:
                    assert content[0]["type"]=="audio"
                    audio = bool(base64.b64decode(content[0]["data"]))
                else:
                    assert content[0]["type"]=="image" and content[0]["data"]!=content[-2]["data"]
                picture = content[-2]["type"]=="image"
                result = answer(json.loads(content[-1]["text"]))
                yield dict(type="response.output.delta",kind="text",text='{"action":"trash"}')
                out = dict(type="response.done",text=json.dumps(result),reason="turn_end")
        elif kind=="gemini-live":
            if "setup" in e:
                assert e["setup"]["model"]=="models/gemini-live-1"
                out = {"setupComplete":{}}
            elif "toolResponse" in e:
                assert e["toolResponse"]["functionResponses"][0]["id"]==str(n)
                out = {"serverContent":{"turnComplete":True}}
            else:
                data = e["realtimeInput"]
                if "audio" in data:
                    audio = bool(data["audio"]["data"])
                if "video" in data:
                    picture = data["video"]["data"].startswith("/9")
                if "text" in data:
                    info = json.loads(data["text"])
                if "activityEnd" in data:
                    result = answer(info)
                    out = dict(toolCall=dict(functionCalls=[dict(name="propose_step",id=str(n),args=result)]))
        else:
            google = kind=="gemini-duplex"
            def call(name,args):
                item = dict(name=name,call_id=str(n))
                if google:
                    return dict(event_type="function_call",arguments=args,**item)
                return dict(type="response.function_call_arguments.done",
                            items=[dict(arguments=json.dumps(args),**item)])
            if t in ("interaction.complete","session.close"):
                out = {"event_type":"interaction.completed"} if google else {"type":"session.closed"}
            if t in ("interaction.create","session.create"):
                if google:
                    assert not e["store"] and e["model"]=="gemini-live-duplex-1"
                    yield {"event_type":"interaction.created"}
                else:
                    assert e["session"]["model"]=="1.3.0.0"
                    yield {"type":"session.created"}
                out = call("get_observation",{})
            if t in ("input.audio.append","input_audio_buffer.append"):
                assert len(base64.b64decode(e["data" if google else "audio"]))==(3200 if google else 640)
                audio = True
            if t in ("input.video.append","input_image_buffer.append"):
                picture = e["data" if google else "image"].startswith("/9")
            if t in ("function_result","conversation.item.create"):
                item = e if google else e["items"][0]
                assert item["call_id"]==str(n)
                data = item["result"] if google else json.loads(item["content"][0]["text"])
                out = call("propose_step",answer(data))
                if fault=="cancel":
                    yield {"event_type":"error"} if google else {"type":"response.canceled"}
                picture = False
        e = yield out


def exchange(messages, event):
    msg = messages.send(event)
    while msg:
        yield msg
        if msg.get("kind")=="listen" or event.get("type")=="session.init" or (msg.get("type") not in ("response.output.delta","response.created","response.text.done",
                                   "session.created","response.canceled") and msg.get("event_type") not in (
                                   "interaction.created","error")):
            return
        msg = next(messages)


if __name__=="__main__":
    kind,fault = sys.argv[1:]
    assert sys.stdin.readline().rstrip("\n")=={
        "qwen-live":"offline\tws-fixture","minicpm-live":"\t19999","minicpm-video":"\t19999"}.get(kind,"offline")
    peer_session = peer(kind,fault)
    initial = next(peer_session)
    if initial:
        print(json.dumps(initial))
    for line in sys.stdin:
        for event in exchange(peer_session,json.loads(line)):
            print(json.dumps(event))
