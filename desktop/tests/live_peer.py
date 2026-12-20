"""macOS only. Exercise real system WebRTC locally, without OpenAI, a key or capture."""
import base64
import ipaddress
import json
import os
import re
import select
import subprocess
import sys
import tempfile
from pathlib import Path
from unittest.mock import patch

HARNESS = r'''
#import <AppKit/AppKit.h>
int air_peer(const char *);
int main(int argc, char **argv) {
    @autoreleasepool {
        NSBitmapImageRep *img=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil pixelsWide:320
            pixelsHigh:180 bitsPerSample:8 samplesPerPixel:3 hasAlpha:NO isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        memset(img.bitmapData,180,img.bytesPerRow*180);
        NSData *jpg=[img representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}];
        printf("%s\n",[jpg base64EncodedStringWithOptions:0].UTF8String);
        fflush(stdout);
        NSString *script=[NSString stringWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]
            encoding:NSUTF8StringEncoding error:nil];
        return air_peer(script.UTF8String);
    }
}
'''
# Receive the packaged application's real offer and answer on this machine.
# No STUN server or OpenAI request. Only delegate after decoding both tracks.
LOOP = r'''
(() => {
  const emit = message => window.webkit.messageHandlers.air.postMessage(message);
  const other = new RTCPeerConnection({iceServers:[]});
  other.ondatachannel = ({channel:events}) => {
    const send = (type,props={}) => events.send(JSON.stringify({type,...props}));
    events.onopen = () => send("session.started",{session:{id:"local"}});
    events.onmessage = ({data}) => {
      const event = JSON.parse(data);
      if (event.type === "session.thinking.append" && event.delegation_id === "test")
        emit({type:"quiet"});
      if (event.type === "session.close") {
        send("session.closed");
        emit({type:"closed"});
      }
    };
    const timer = setInterval(async () => {
      const stats = [...(await other.getStats()).values()].filter(s=>s.type==="inbound-rtp");
      if(stats.some(s=>s.kind==="audio" && s.totalAudioEnergy>0) &&
         stats.some(s=>s.kind==="video" && s.framesDecoded>0)) {
        clearInterval(timer);
        send("session.input_transcript.delta",{delta:"fixture"});
        send("session.delegation.created",{delegation:{target:"client",id:"test"}});
      }
    },150);
  };
  window.airReceive = async offer => {
    await other.setRemoteDescription(offer);
    await other.setLocalDescription(await other.createAnswer());
    if (other.iceGatheringState !== "complete") await new Promise((resolve,reject) => {
      const timeout=setTimeout(reject,7000);
      other.onicegatheringstatechange = () => {
        if (other.iceGatheringState === "complete") {
          clearTimeout(timeout);
          resolve();
        }
      };
    });
    emit({type:"answer",sdp:other.localDescription.sdp});
  };
})();
'''


def main():
    sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
    from airstep.gpt_live import GPTLive, LivePeer, MODEL, PLANNER
    from airstep.computer import Computer
    binary=Path(sys.argv[1] if len(sys.argv)>1 else "build/rust/target/release/airstep-desktop").resolve(strict=True)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root/"loop.js").write_text(LOOP)
        (root/"test.m").write_text(HARNESS)
        subprocess.run(["clang","-fobjc-arc","-fmodules","-framework","AppKit","-framework","WebKit",
                        "desktop/src/live_peer.m",root/"test.m","-o",root/"test"],check=True)
        with subprocess.Popen([root/"test",root/"loop.js"],stdin=-1,stdout=-1,bufsize=0,env={}) as p:
            def read():
                if not select.select([p.stdout],[],[],12)[0]:
                    raise TimeoutError("No WebRTC event")
                raw=p.stdout.readline()
                if not raw:
                    raise RuntimeError(p.wait())
                return raw

            def numeric(sdp):
                # Keep every candidate local to this Mac. No external signaling,
                # need for multicast DNS, or dependence on public STUN servers.
                interfaces=subprocess.check_output(["/sbin/ifconfig"],text=True)
                ips=map(ipaddress.ip_address,re.findall(r"inet ([0-9.]+) ",interfaces))
                addresses=[str(a) for a in ips if a.is_private and not a.is_link_local and not a.is_loopback]
                addresses=addresses or ["127.0.0.1"]
                lines=[]
                for line in sdp.split("\r\n"):
                    if not line.startswith("a=candidate:"):
                        lines.append(line)
                        continue
                    fields=line.split()
                    for address in addresses[::-1]:
                        fields[4]=address
                        lines.append(" ".join(fields))
                return "\r\n".join(lines)

            def local_post(peer,path,body,epoch=None):
                if path=="/v1/live/sessions":
                    assert body["session"]["model"]==MODEL
                    sdp=body["transport"]["sdp"]
                    assert "opus/48000" in sdp and "a=sendonly" in sdp and "a=group:BUNDLE" in sdp
                    p.stdin.write(json.dumps(dict(type="offer",sdp=numeric(sdp))).encode()+b"\n")
                    answer=json.loads(read())
                    assert answer["type"]=="answer"
                    answer["sdp"]=numeric(answer["sdp"])
                    return dict(session=dict(id="local"),transport=dict(type="webrtc",sdp=answer["sdp"]))
                assert path=="/v1/responses" and body["model"]==PLANNER
                content=body["input"][0]["content"]
                assert json.loads(content[0]["text"])["liveTranscriptHint"]=="fixture"
                assert content[1]["image_url"].endswith(jpeg)
                assert json.loads(read())["type"]=="quiet"
                proposal=dict(action="open",value="browser",evidence="fixture",verified=False)
                part=dict(type="output_text",text=json.dumps(proposal))
                return dict(status="completed",output=[dict(type="message",content=[part])])

            with patch.dict(os.environ,AIRSTEP_VISION=str(binary)),patch.object(LivePeer,"_post",local_post):
                model=GPTLive(credential="offline")
                try:
                    jpeg=read().decode().strip()
                    model.media("begin")
                    ticket=model.stamp()
                    for i in range(6):
                        model.media("a:"+base64.b64encode((b"\x00\x30"*24+b"\x00\xd0"*24)*25).decode())
                    step=Computer(model,"打开浏览器","Darwin").decide(jpeg,ticket=ticket,frame=1)
                    assert step=={"step":"open 7"}
                    model.media("end")
                    assert json.loads(read())["type"]=="closed"
                    assert ticket[0].closed.wait(3)
                    print("PASS local WebRTC, nonzero audio, decoded synthetic video, simulated delegation and action proposal, close")
                finally:
                    model.close()
                    p.kill()


if __name__=="__main__":
    main()
