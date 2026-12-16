"use strict";
const $ = selector => document.querySelector(selector);
const secret = location.hash.slice(1) || sessionStorage.getItem("session") || "";
sessionStorage.setItem("session", secret);
history.replaceState(null, "", "/");
const Recognition = window.SpeechRecognition || window.webkitSpeechRecognition;
const synth = window.speechSynthesis;
const video = $("video");
const state = message => { $("#state").textContent = message; };
const tracksOff = stream => stream?.getTracks().forEach(track => track.stop());
let info, generation = 0, sharing = null, mic = null, pending = null;
let busy = false, consent = false, lastEsc = -Infinity, locked = false;

async function api(path, body = {}, keepalive = false) {
  const audio = body instanceof Blob;
  const response = await fetch("/" + path, {
    method: "POST", keepalive,
    headers: {"X-Airstep": secret, "Content-Type": audio ? body.type : "application/json"},
    body: audio ? body : JSON.stringify(body)
  });
  const result = await response.json();
  if (!response.ok) throw Error(result.error || "服务暂不可用");
  return result;
}

function controls() {
  const blocked = !info || locked || busy;
  $("#submit").disabled = $("#text").disabled = blocked || !!mic;
  $("#listen").disabled = blocked || !(info?.stt ? window.MediaRecorder && navigator.mediaDevices?.getUserMedia : Recognition);
  $("#listen").classList.toggle("active", !!mic);
  $("#listen use").setAttribute("href", mic ? "#stop" : "#mic");
  $("#share").disabled = !sharing && (!info || locked || !navigator.mediaDevices?.getDisplayMedia);
  for (const button of document.querySelectorAll(".examples button")) button.disabled = blocked || !!mic;
  $("#approval").hidden = !pending;
  $("#confirm").disabled = blocked;
}

function append(text, kind, steps = [], source = "") {
  $("#intro").hidden = true;
  const row = document.createElement("article");
  row.className = kind;
  if (kind !== "user") {
    const heading = document.createElement("b");
    heading.textContent = {model: "Airstep · 本机模型", direct: "Airstep · 快速指令"}[source] || "Airstep";
    row.append(heading);
  }
  row.append(document.createTextNode(text));
  if (steps.length) {
    const list = document.createElement("ol");
    for (const step of steps) {
      const item = document.createElement("li");
      item.textContent = step;
      list.append(item);
    }
    row.append(list);
  }
  $("#log").append(row);
  $("#thread").scrollTop = $("#thread").scrollHeight;
}

function speak(text) {
  if (!$("#voice").checked || !synth) return;
  synth.cancel();
  const utterance = new SpeechSynthesisUtterance(text);
  utterance.lang = $("#lang").value;
  utterance.voice = synth.getVoices().find(v => v.localService && v.lang === utterance.lang) || null;
  const id = generation;
  utterance.onerror = e => {
    if (id === generation && !["interrupted", "canceled"].includes(e.error)) state("无法朗读，请检查语音包与声音设置。");
  };
  synth.speak(utterance);
}

function frame() {
  if (!sharing) return null;
  if (video.readyState < 2 || !video.videoWidth || sharing.getVideoTracks()[0].muted) {
    throw Error("共享画面尚未就绪，请稍后再试。");
  }
  const canvas = document.createElement("canvas");
  const scale = Math.min(1, 1280 / Math.max(video.videoWidth, video.videoHeight));
  canvas.width = Math.max(1, Math.round(video.videoWidth * scale));
  canvas.height = Math.max(1, Math.round(video.videoHeight * scale));
  canvas.getContext("2d").drawImage(video, 0, 0, canvas.width, canvas.height);
  const thumb = document.createElement("canvas");
  thumb.width = 64;
  thumb.height = 36;
  const context = thumb.getContext("2d");
  context.drawImage(canvas, 0, 0, 64, 36);
  const pixels = context.getImageData(0, 0, 64, 36).data;
  let gray = "";
  for (let i = 0; i < pixels.length; i += 4) {
    gray += String.fromCharCode((pixels[i] + 2*pixels[i+1] + pixels[i+2]) >> 2);
  }
  return {source: sharing.getVideoTracks()[0].id, thumbnail: btoa(gray),
    width: canvas.width, height: canvas.height, url: canvas.toDataURL("image/jpeg", 0.74)};
}

function unshare() {
  tracksOff(sharing);
  sharing = video.srcObject = null;
  video.hidden = true;
  $("#placeholder").hidden = false;
  $("#share").textContent = "选择共享窗口";
}
$("#share").onclick = async () => {
  if (sharing) return stop();
  const id = generation;
  try {
    const stream = await navigator.mediaDevices.getDisplayMedia({video: true, audio: false});
    if (id !== generation || sharing) return tracksOff(stream);
    sharing = video.srcObject = stream;
    stream.getVideoTracks()[0].onended = () => { if (sharing === stream) stop(); };
    video.hidden = false;
    $("#placeholder").hidden = true;
    $("#share").textContent = "停止共享";
    await video.play();
  } catch {
    unshare();
    state("共享已取消或浏览器无法捕获画面。");
  }
};

function releaseMic() {
  const old = mic;
  mic = null;
  old?.recognition?.abort();
  if (old?.recorder?.state === "recording") old.recorder.stop();
  tracksOff(old?.stream);
  clearTimeout(old?.timer);
}

async function stop(clear = false, fromServer = false) {
  const id = ++generation;
  pending = null;
  busy = true;
  $("dialog").close();
  releaseMic();
  synth?.cancel();
  unshare();
  if (clear) {
    $("#log").replaceChildren();
    $("#intro").hidden = false;
    $("#text").value = "";
    locked = false;
    lastEsc = -Infinity;
  }
  controls();
  state("正在停止…");
  try {
    if (!fromServer) await api("stop", {clear}, true);
    if (generation === id) state(locked ? "已锁定。清空对话后可重新开始。" : clear ? "" : "已停止。");
  } catch {
    state("无法确认服务已停止。请勿按 F8，在终端用 Ctrl+C 退出。");
  } finally {
    if (generation === id) { busy = false; controls(); }
  }
}
$("#stopAll").onclick = $("#cancel").onclick = () => stop();
$("#clear").onclick = () => stop(true);
window.addEventListener("keydown", e => {
  if (e.key !== "Escape" || e.repeat) return;
  e.preventDefault();
  const now = performance.now();
  if (now - lastEsc < 1000) locked = true;
  lastEsc = now;
  stop();
});
window.addEventListener("pagehide", () => {
  generation++;
  releaseMic();
  unshare();
  synth?.cancel();
  if (info) api("stop", {clear: true}, true).catch(() => {});
});

async function ask(text) {
  text = text.trim();
  if (!text || !info || busy || locked || mic) return;
  if (/^(停止|停|取消|停下|stop|cancel)[。！？.!?]*$/i.test(text)) return stop();
  const id = ++generation;
  synth?.cancel();
  pending = null;
  busy = true;
  controls();
  state("正在处理…");
  $("#text").value = "";
  append(text, "user");
  try {
    const result = await api("ask", {text, frame: frame()});
    if (id !== generation) return;
    append(result.reply, "assistant", result.steps, result.source);
    state("changed" in result ? (result.changed ? "已获取新画面" : "画面与上轮相同") : "");
    if (result.ticket) {
      pending = result;
      $("#confirm").textContent = result.automatic ? "确认整份计划" : "确认这一步";
      $("#pending").textContent = (result.automatic ? "自动执行 · " : "真实操作 · ") +
        result.steps.join(" → ") + (result.visual ? " · 逐步核对画面" : "");
    }
    speak(result.spoken || result.reply);
  } catch (error) {
    if (id === generation) { state(""); append(error.message, "error"); speak(error.message); }
  } finally {
    if (id === generation) { busy = false; controls(); $("#text").focus(); }
  }
}
$("form").onsubmit = e => { e.preventDefault(); ask($("#text").value); };
for (const button of document.querySelectorAll(".examples button")) button.onclick = () => ask(button.textContent);
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

// Only capture on a server-issued challenge. Never reuse a frame from a previous step.
async function supplyFrames(id, ticket, stream) {
  let sample = {};
  while (generation === id && pending?.ticket === ticket) {
    const progress = await api("progress", {ticket, ...sample});
    sample = {};
    if (generation !== id || pending?.ticket !== ticket) return;
    if (progress.status) state(progress.status);
    if (progress.request) {
      const start = video.currentTime;
      const sampleAfter = performance.now() + 280;
      const deadline = performance.now() + 4300;
      do {
        await delay(80);
        if (generation !== id || pending?.ticket !== ticket) return;
        if (!stream || stream !== sharing || stream.getVideoTracks()[0].readyState !== "live" ||
            performance.now() > deadline) throw Error("共享画面中断或冻结。");
      } while (performance.now() < sampleAfter || video.currentTime <= start);
      sample = {request: progress.request, frame: frame()};
    } else await delay(180);
  }
}

$("#confirm").onclick = async () => {
  if (!pending || busy) return;
  const id = ++generation;
  synth?.cancel();
  busy = true;
  controls();
  state("移到目标，按 F8 执行。按 Esc 取消。");
  try {
    const {ticket, visual} = pending;
    const confirmation = api("confirm", {ticket});
    if (visual) supplyFrames(id, ticket, sharing).catch(async error => {
      if (generation !== id || pending?.ticket !== ticket) return;
      await stop();
      append(error.message, "error");
    });
    const result = await confirmation;
    if (id === generation) {
      append(result.reply, "assistant", result.results);
      state("");
      speak(result.reply);
    }
  } catch (error) {
    if (id === generation) state(error.message);
  } finally {
    if (id === generation) { pending = null; busy = false; controls(); }
  }
};

function finish(turn, text, error) {
  if (mic !== turn) return;
  releaseMic();
  controls();
  state(error || "");
  if (text) ask(text);
}
function endRecording() {
  if (mic?.recognition) mic.recognition.stop();
  if (mic?.recorder?.state === "recording") mic.recorder.stop();
}

async function recordLocal(turn) {
  const stream = await navigator.mediaDevices.getUserMedia({audio: true});
  if (mic !== turn) return tracksOff(stream);
  turn.stream = stream;
  const recorder = turn.recorder = new MediaRecorder(stream);
  const chunks = [];
  recorder.ondataavailable = e => chunks.push(e.data);
  recorder.onerror = () => finish(turn, null, "录音失败。");
  recorder.onstop = async () => {
    tracksOff(stream);
    if (mic !== turn) return;
    state("正在本机转写…");
    try {
      const audio = new Blob(chunks, {type: recorder.mimeType.split(";")[0]});
      const result = await api("transcribe", audio);
      finish(turn, result.text);
    } catch (error) { finish(turn, null, error.message); }
  };
  recorder.start();
  state("正在录音，点麦克风结束，最长 20 秒。");
  turn.timer = setTimeout(() => { if (mic === turn) endRecording(); }, 20000);
}

async function listen() {
  synth?.cancel();
  const turn = mic = {};
  pending = null;
  controls();
  state("正在打开麦克风…");
  try {
    if (info.stt) return await recordLocal(turn);
    const recognition = turn.recognition = new Recognition();
    recognition.lang = $("#lang").value;
    recognition.interimResults = true;
    recognition.continuous = false;
    recognition.onstart = () => { if (mic === turn) state("正在听…"); };
    recognition.onresult = event => {
      if (mic !== turn) return;
      const result = event.results[event.resultIndex];
      if (result.isFinal) finish(turn, result[0].transcript);
      else state(result[0].transcript);
    };
    recognition.onerror = () => finish(turn, null, "识别失败，请检查麦克风权限或使用本机转写。");
    recognition.onend = () => finish(turn, null, "没有听清，请重试。");
    recognition.start();
  } catch { finish(turn, null, "无法启动录音，请检查浏览器和麦克风。"); }
}
$("#listen").onclick = () => {
  if (mic) return endRecording();
  synth?.cancel();
  if (consent) listen();
  else $("dialog").showModal();
};
$("#allow").onclick = () => {
  consent = true;
  $("dialog").close();
  listen();
};
$("#decline").onclick = () => $("dialog").close();
$("#voice").onchange = () => { if (!$("#voice").checked) synth?.cancel(); };

async function init() {
  controls();
  try {
    info = await api("info");
    if (info.tray) {
      const timer = setInterval(async () => {
        try {
          const result = await api("control");
          if (result.stopId > info.stopId) {
            info.stopId = result.stopId;
            await stop(false, true);
          }
        } catch {
          clearInterval(timer);
          locked = true;
          await stop();
        }
      }, 700);
    }
    $("#platform").textContent = (info.system === "Darwin" ? "macOS" : info.system) + " · 本机会话";
    $("#provider").textContent = info.model ? "本机模型 · " + info.model : "本地指令模式 · 未连接模型";
    $("#mode").textContent = info.auto ? "计划确认" : info.drive ? "逐步确认" : "仅预演";
    if (info.drive) {
      $("#mode").classList.add("live");
      $("#notice").textContent = info.auto ? "确认后自动执行导航计划，逐步验证。Esc 可中断。" :
        "真实输入须逐步确认。模型建议仅预演。";
    }
    if (info.model) $("#screenInfo").textContent = "提问时截取一帧，开放问题会把画面交给本机模型。";
    if (info.drive) $("#screenInfo").textContent = "请只共享目标窗口。执行前后会采样，共享画面交给已连接的本机视觉模型。";
    if (!navigator.mediaDevices?.getDisplayMedia) $("#screenInfo").textContent = "浏览器不支持共享屏幕。";
    $("#voice").disabled = !synth;
    $("#voice").checked = !!synth;
    controls();
    const usage = info.stt ? "录音会发送到指定的本机转写服务。" :
      "浏览器可能将音频发送至厂商的识别服务。";
    $("#consent").textContent = usage;
    $("#speechInfo").textContent = ($("#listen").disabled ? "语音输入不可用。" : usage) +
      (synth ? "朗读优先使用本机语音，其他声音可能联网。" : "当前浏览器不支持朗读。");
  } catch (error) {
    $("#mode").textContent = "未连接";
    state(error.message);
  }
}
init();
