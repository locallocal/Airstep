// Bundled, non-navigating media adapter. The native host is the sole source
// of PCM and JPEG. Never attach a remote track to a playback device.
(() => {
  const emit = message => window.webkit.messageHandlers.air.postMessage(message);
  // Negotiate one ICE transport for the three sections. Separate transports
  // can leave WebKit stuck gathering candidates in the packaged application.
  const pc = new RTCPeerConnection({iceServers: [], bundlePolicy: "max-bundle"});
  const audio = new AudioContext();
  const sink = audio.createMediaStreamDestination();
  const canvas = document.createElement("canvas");
  canvas.width = 1280;
  canvas.height = 720;
  const ctx = canvas.getContext("2d", {alpha: false});
  const video = canvas.captureStream().getVideoTracks()[0];
  pc.addTrack(sink.stream.getAudioTracks()[0], sink.stream);
  const sender = pc.addTransceiver("video", {direction: "sendonly"});
  const codecs = RTCRtpSender.getCapabilities("video").codecs.filter(c => c.mimeType.toLowerCase() === "video/h264");
  if (codecs.length && sender.setCodecPreferences) sender.setCodecPreferences(codecs);
  const channel = pc.createDataChannel("oai-events");
  let started = false, next = 0, current;
  const fail = reason => emit({type:"peer.error", reason});
  pc.onconnectionstatechange = () => {
    if (["failed","closed"].includes(pc.connectionState)) fail("connection");
  };
  channel.onclose = () => fail("closed");
  // A transcript can arrive while the sender is attaching its first track.
  let events = Promise.resolve();
  channel.onmessage = e => { events = events.then(() => handle(e.data)); };
  async function handle(data) {
    try {
      const event = JSON.parse(data);
      if (event.type === "session.started") {
        if (started || sender.currentDirection !== "sendonly") return fail("video");
        await sender.sender.replaceTrack(video);
        await audio.resume();
        if (audio.state !== "running") return fail("audio");
        started = true;
      }
      if (["session.started","session.closed","session.delegation.created",
           "session.input_transcript.delta","error","session.error"].includes(event.type)) emit(event);
    } catch { fail("protocol"); }
  };
  window.airReceive = async packet => {
    if (packet.type === "answer") {
      audio.resume().catch(() => fail("audio"));
      await pc.setRemoteDescription({type:"answer",sdp:packet.sdp});
      return;
    }
    if (!started) throw Error("not ready");
    if (packet.type === "pcm") {
      const bytes = atob(packet.data);
      const buf = audio.createBuffer(1, bytes.length/2, 24000);
      const samples = buf.getChannelData(0);
      for (let i=0;i<samples.length;i++) {
        const n = bytes.charCodeAt(2*i) | (bytes.charCodeAt(2*i+1)<<8);
        samples[i] = (n<<16>>16)/32768;
      }
      next = Math.max(next, audio.currentTime+.01);
      if (next-audio.currentTime>8) throw Error("audio backlog");
      const source = audio.createBufferSource();
      source.buffer = buf;
      source.connect(sink);
      source.start(next);
      next += buf.duration;
    } else if (packet.type === "jpeg") {
      const img = new Image();
      img.src = "data:image/jpeg;base64,"+packet.data;
      await img.decode();
      const scale = Math.min(1280/img.width, 720/img.height);
      const w=img.width*scale, h=img.height*scale;
      current = img;
      // A newly attached sender can miss the first canvas update before
      // its encoder is ready. Redraw only the most recent authorized frame.
      const paint = () => {
        if (current !== img) return;
        ctx.fillStyle = "black";
        ctx.fillRect(0,0,1280,720);
        ctx.drawImage(img,(1280-w)/2,(720-h)/2,w,h);
        video.requestFrame?.();
      };
      paint();
      for (const delay of [120,400,1000,2000,3500,5000]) setTimeout(paint,delay);
    } else if (packet.type === "event") {
      if (packet.event.type === "session.close") {
        current = null;
        video.stop();
        sink.stream.getTracks().forEach(track => track.stop());
        audio.close();
      }
      channel.send(JSON.stringify(packet.event));
    } else throw Error("unexpected packet");
  };
  (async () => {
    const offer = await pc.createOffer();
    await pc.setLocalDescription(offer);
    if (pc.iceGatheringState !== "complete") await new Promise((resolve,reject) => {
      const timeout = setTimeout(reject, 7000);
      pc.onicegatheringstatechange = () => {
        if (pc.iceGatheringState === "complete") {
          clearTimeout(timeout);
          pc.onicegatheringstatechange = null;
          resolve();
        }
      };
      pc.onicegatheringstatechange();
    });
    emit({type:"offer", sdp:pc.localDescription.sdp});
  })().catch(() => fail("offer"));
})();
