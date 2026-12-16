"use strict";
// Sample a small fingerprint locally. A full JPEG is made only for a question or
// a unique verification challenge. Unchanged frames never queue up for upload.
class ScreenMonitor {
  constructor(video, label) {
    this.video = video;
    this.label = label;
    this.thumb = document.createElement("canvas");
    this.thumb.width = 64;
    this.thumb.height = 36;
    this.ctx = this.thumb.getContext("2d", {willReadFrequently:true});
    this.sequence = 0;
  }
  start(stream) {
    this.stop();
    this.stream = stream;
    this.label.hidden = false;
    this.label.textContent = "正在连接共享窗口…";
    this.timer = setInterval(() => this.observe(), 100);
  }
  stop() {
    clearInterval(this.timer);
    this.stream = this.last = this.anchor = null;
    this.ctx.clearRect(0, 0, 64, 36);
    this.label.hidden = true;
  }
  valid() {
    const track = this.stream?.getVideoTracks()[0];
    return track?.readyState === "live" && !track.muted && this.video.readyState >= 2 &&
      this.video.videoWidth && this.video.videoHeight;
  }
  fingerprint() {
    this.ctx.drawImage(this.video, 0, 0, 64, 36);
    const pixels = this.ctx.getImageData(0, 0, 64, 36).data;
    let rgb = "";
    for (let i=0; i<pixels.length; i+=4) {
      rgb += String.fromCharCode(pixels[i], pixels[i+1], pixels[i+2]);
    }
    return rgb;
  }
  difference(a, b) {
    if (!a || !b) return Infinity;
    let changed = 0;
    for (let i=0; i<a.length; i+=3) {
      if (Math.abs(a.charCodeAt(i)-b.charCodeAt(i)) > 15 ||
          Math.abs(a.charCodeAt(i+1)-b.charCodeAt(i+1)) > 15 ||
          Math.abs(a.charCodeAt(i+2)-b.charCodeAt(i+2)) > 15) changed++;
    }
    return changed;
  }
  clock() {
    return this.video.getVideoPlaybackQuality?.().totalVideoFrames || this.video.currentTime;
  }
  observe() {
    if (!this.valid()) {
      this.label.textContent = "共享信号中断";
      return;
    }
    const clock = this.clock();
    if (clock === this.last?.clock) {
      if (performance.now() - this.last.time > 4000) this.label.textContent = "等待新画面";
      return;
    }
    const hash = this.fingerprint();
    const changed = this.difference(hash, this.last?.hash) > 4;
    this.last = {hash, clock, time:performance.now()};
    this.label.textContent = changed ? "画面已更新" : "共享中 · 画面稳定";
  }
  capture() {
    if (!this.stream) return null;
    if (!this.valid()) throw Error("共享画面尚未就绪，请稍后再试。");
    const canvas = document.createElement("canvas"), v = this.video;
    const scale = Math.min(1, 1280 / Math.max(v.videoWidth, v.videoHeight));
    canvas.width = Math.max(1, Math.round(v.videoWidth * scale));
    canvas.height = Math.max(1, Math.round(v.videoHeight * scale));
    canvas.getContext("2d").drawImage(v, 0, 0, canvas.width, canvas.height);
    this.anchor = this.fingerprint();
    return {source:this.stream.getVideoTracks()[0].id, sequence:++this.sequence,
      thumbnail:btoa(this.anchor), width:canvas.width, height:canvas.height,
      url:canvas.toDataURL("image/jpeg", 0.78)};
  }
  async fresh(stream, afterInput, current) {
    const start = performance.now();
    let clock = this.clock(), previous = null;
    while (current()) {
      await new Promise(resolve => setTimeout(resolve, 45));
      if (!current()) return null;
      const elapsed = performance.now() - start;
      if (elapsed > 4400 || !stream || stream !== this.stream || !this.valid()) {
        throw Error("共享画面中断或冻结。");
      }
      if (this.clock() === clock) continue;
      clock = this.clock();
      if (!afterInput) return this.capture();
      const hash = this.fingerprint();
      // Wait for a change followed by a quiet frame, including slow applications.
      // Tiny changes fall back to full-frame comparison after the bounded wait.
      if (this.difference(hash, previous) <= 4 &&
          (this.difference(hash, this.anchor) > 0 || elapsed >= 2500)) return this.capture();
      previous = hash;
    }
    return null;
  }
}
