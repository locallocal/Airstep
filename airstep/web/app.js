"use strict";
const $ = selector => document.querySelector(selector);
const secret = location.hash.slice(1) || sessionStorage.getItem("session") || "";
sessionStorage.setItem("session", secret);
const preferences = location.pathname === "/preferences";
history.replaceState(null, "", location.pathname);
if (preferences) {
  document.title = "Airstep · 模型与服务";
  document.body.classList.add("preferences");
  $(".workspace").hidden = $("#stopAll").hidden = true;
  for (const section of document.querySelectorAll("aside section:not(#environment)")) section.hidden = true;
  $("#environment").append($("#state"));
}
$("main").hidden = false;
const Recognition = window.SpeechRecognition || window.webkitSpeechRecognition;
const video = $("video");
const screenFeed = new ScreenMonitor(video, $("#signal"));
let turns = 0, nextTurn, expiry;
const state = message => { $("#state").textContent = message; };
const tracksOff = stream => stream?.getTracks().forEach(track => track.stop());
let info, generation = 0, sharing = null, mic = null, pending = null;
let busy = false, consent = false, lastEsc = -Infinity, locked = false;

async function api(path, body = {}, keepalive = false) {
  const audio = body instanceof Blob;
  const response = await fetch("/" + path, {
    method: "POST", keepalive,
    headers: {"X-Airstep": secret, "X-Airstep-Profile": String(info?.profile ?? 0), "Content-Type": audio ? body.type : "application/json"},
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
  $("#read").hidden = !info?.reader || !sharing;
  $("#read").disabled = blocked || !!mic;
  $("#configure").disabled = blocked || !!mic || info?.drive || turns > 0;
  $("#configure").hidden = !!info?.drive;
  $("#continuous").disabled = blocked || !!mic || !!info?.stt || $("#listen").disabled;
  $("#listen").classList.toggle("active", !!mic);
  $("#listen use").setAttribute("href", mic ? "#stop" : "#mic");
  $("#share").disabled = !sharing && (blocked || !!mic || !navigator.mediaDevices?.getDisplayMedia);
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
    heading.textContent = {model: "Airstep · " + (provider()?.label || "本机模型"), direct: "Airstep · 快速指令", guide: "Airstep · 本机文字查找"}[source] || "Airstep";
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
  if ($("#log").childElementCount > 100) $("#log").firstElementChild.remove();
  $("#thread").scrollTop = $("#thread").scrollHeight;
  return row;
}

function endLoop() {
  turns = 0;
  clearTimeout(nextTurn);
  $("#continuous").checked = false;
}

function clearApproval() {
  clearInterval(expiry);
  $("#countdown").textContent = "";
  pending = null;
}

function countdown(start) {
  const ticket = pending.ticket;
  function tick() {
    if (pending?.ticket !== ticket) return;
    const seconds = Math.ceil(30 - (performance.now() - start) / 1000);
    if (seconds <= 0) {
      clearApproval();
      controls();
      state("确认已过期，请重新提交。");
    } else $("#countdown").textContent = seconds + " 秒内确认";
  }
  expiry = setInterval(tick, 250);
  tick();
}

// Show one still image with non-interactive marks. Never map pixels to the OS.
function guideImage(row, sample, result, id) {
  const boxes = result.regions || (result.steps || []).flatMap(step => {
    const m = /^click (\d+) (\d+)$/.exec(step);
    return m ? [{box:[Number(m[1])/sample.width, Number(m[2])/sample.height, 0, 0]}] : [];
  });
  if (result.lines?.length) {
    const details = document.createElement("details"), title = document.createElement("summary");
    title.textContent = "识别内容 · 最多显示 30 行";
    const content = document.createElement("p");
    content.textContent = result.lines.join("\n");
    details.append(title, content);
    details.open = true;
    row.append(details);
  }
  if (!boxes.length) return;
  const image = new Image();
  image.onload = () => {
    if (id !== generation || !sharing) return;
    const canvas = document.createElement("canvas");
    canvas.width = sample.width;
    canvas.height = sample.height;
    canvas.setAttribute("aria-label", "提问时的画面与位置标记，仅供参考");
    const ctx = canvas.getContext("2d");
    ctx.drawImage(image, 0, 0);
    for (const {box:[x,y,w,h]} of boxes) {
      ctx.beginPath();
      if (w && h) ctx.rect(x*canvas.width-3,y*canvas.height-3,w*canvas.width+6,h*canvas.height+6);
      else ctx.arc(x*canvas.width, y*canvas.height, 15, 0, Math.PI*2);
      ctx.lineWidth = 7; ctx.strokeStyle = "white"; ctx.stroke();
      ctx.lineWidth = 4; ctx.strokeStyle = "#008475"; ctx.stroke();
    }
    row.append(canvas);
    $("#thread").scrollTop = $("#thread").scrollHeight;
  };
  image.src = sample.url;
}

function unshare() {
  screenFeed.stop();
  $("#log").querySelectorAll("canvas,details").forEach(el => el.remove());
  tracksOff(sharing);
  sharing = video.srcObject = null;
  video.hidden = true;
  $("#placeholder").hidden = false;
  $("#share").textContent = "选择共享窗口";
}
$("#share").onclick = async () => {
  if (sharing) return stop();
  // Revoke a previous nonvisual approval before switching to a shared target.
  if (pending) void stop();
  const id = generation;
  try {
    const stream = await navigator.mediaDevices.getDisplayMedia({video: true, audio: false});
    if (id !== generation || sharing) return tracksOff(stream);
    sharing = video.srcObject = stream;
    screenFeed.start(stream);
    stream.getVideoTracks()[0].onended = () => { if (sharing === stream) stop(); };
    video.hidden = false;
    $("#placeholder").hidden = true;
    $("#share").textContent = "停止共享";
    await video.play();
    if (sharing === stream) controls();
  } catch {
    if (id !== generation) return;
    unshare();
    controls();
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
  clearApproval();
  endLoop();
  busy = true;
  $("#latency").textContent = "";
  $("#permission").close();
  $("#settings").close();
  releaseMic();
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
  if (preferences || e.key !== "Escape" || e.repeat) return;
  e.preventDefault();
  const now = performance.now();
  if (now - lastEsc < 1000) locked = true;
  lastEsc = now;
  stop();
});
window.addEventListener("pagehide", () => {
  generation++;
  endLoop();
  releaseMic();
  unshare();
  if (!preferences && info) api("stop", {clear: true}, true).catch(() => {});
});

async function ask(text, fromMic = false) {
  text = text.trim();
  if (!text || !info || busy || locked || mic) return;
  if (/^(停止|停|取消|停下|stop|cancel)[。！？.!?]*$/i.test(text)) return stop();
  const id = ++generation;
  if (!fromMic) endLoop();
  clearApproval();
  $("#log").querySelectorAll("canvas,details").forEach(el => el.remove());
  busy = true;
  controls();
  state("正在处理…");
  $("#text").value = "";
  append(text, "user");
  try {
    const started = performance.now();
    const sample = screenFeed.capture();
    const captured = performance.now();
    const result = await api("ask", {text, frame: sample});
    if (id !== generation) return;
    const row = append(result.reply, "assistant", result.steps, result.source);
    if (sample) guideImage(row, sample, result, id);
    $("#latency").textContent = (sample ? "取帧 " + Math.round(captured-started) + " · " : "") +
      "处理 " + result.planMs + " · 总计 " + Math.round(performance.now()-started) + " ms";
    state("changed" in result ? (result.changed ? "已获取新画面" : "画面与上轮相同") : "");
    if (result.ticket) {
      endLoop();
      pending = result;
      countdown(performance.now());
      $("#confirm").textContent = result.automatic ? "确认整份计划" : "确认这一步";
      $("#pending").textContent = (result.automatic ? "自动执行 · " : "真实操作 · ") +
        result.steps.join(" → ") + (result.visual ? " · 逐步核对画面" : "");
    }
    if (fromMic && turns && --turns === 0) endLoop();
    if (fromMic && turns) {
      nextTurn = setTimeout(() => {
        if (id === generation && turns && !busy && !locked && !pending && !mic && !document.hidden) listen();
      }, 320);
    }
  } catch (error) {
    if (id === generation) { endLoop(); state(""); append(error.message, "error"); }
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
      const fresh = await screenFeed.fresh(stream, progress.afterInput,
        () => generation === id && pending?.ticket === ticket);
      if (!fresh) return;
      sample = {request: progress.request, frame: fresh};
    } else await delay(80);
  }
}

$("#confirm").onclick = async () => {
  if (!pending || busy) return;
  clearInterval(expiry);
  $("#countdown").textContent = "";
  const id = ++generation;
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
      const row = append(result.reply, "assistant", result.results);
      for (const step of result.trace || []) {
        const detail = document.createElement("div");
        detail.className = "trace";
        detail.textContent = "第 " + step.step + " 步 · 预检 " + step.precheckMs + " · 派发 " +
          step.dispatchMs + " · 等待画面 " + step.feedbackMs +
          (step.verifyMs == null ? "" : " · 核验 " + step.verifyMs) + " ms";
        row.append(detail);
      }
      state("");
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
  if (text) ask(text, true);
  else { endLoop(); controls(); }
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
  if (mic || busy || locked || !info) return;
  clearTimeout(nextTurn);
  const turn = mic = {};
  clearApproval();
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
      else if (/^(停止|停下|取消|stop|cancel)[。！？.!?]*$/i.test(result[0].transcript.trim())) stop();
      else state(result[0].transcript);
    };
    recognition.onerror = () => finish(turn, null, "识别失败，请检查麦克风权限或使用本机转写。");
    recognition.onend = () => finish(turn, null, "没有听清，请重试。");
    recognition.start();
    turn.timer = setTimeout(() => finish(turn, null, "等待语音超时，已关闭麦克风。"), 20000);
  } catch { finish(turn, null, "无法启动录音，请检查浏览器和麦克风。"); }
}
$("#listen").onclick = () => {
  if (mic) { endLoop(); return endRecording(); }
  if (consent && !$("#continuous").checked) listen();
  else {
    $("#loopNotice").hidden = !$("#continuous").checked;
    $("#permission").showModal();
  }
};
$("#allow").onclick = () => {
  consent = true;
  turns = $("#continuous").checked && !info.stt ? 5 : 0;
  $("#permission").close();
  listen();
};
$("#decline").onclick = () => { endLoop(); $("#permission").close(); };
$("#continuous").onchange = () => {
  if (!$("#continuous").checked) { endLoop(); controls(); }
};
document.addEventListener("visibilitychange", () => {
  if (document.hidden && (turns || mic)) stop();
});
$("#read").onclick = () => ask("读屏");
function provider(kind = info.provider) {
  return info.providers.find(p => p.id === kind);
}
function destination() {
  const selected = provider($("#providerKind").value);
  $("#modelPort").hidden = !!selected;
  $("#modelName").placeholder = selected && !selected.keyName ? "模型名（留空用默认）" : "模型名";
  $("#externalRow").hidden = !selected;
  $("#imagesRow").hidden = !selected?.images;
  $("#allowImages").checked = $("#externalConsent").checked = false;
  $("#destination").textContent = !selected ? "127.0.0.1 · 开放问题和共享截图交给本机服务。两格均留空时原生端无法控制。" :
    selected.keyName ? (selected.host || "未设置 AIRSTEP_API_BASE") + " · 读取启动环境中的 " + selected.keyName :
    (selected.available ? "已找到程序" : "未找到程序") + (selected.images ? " · 允许截图后会写入临时图片并交给 Codex，结束后清理。" : " · 仅文字。") + "使用已有登录，可能联网。";
}
$("#providerKind").onchange = () => {
  $("#modelName").value = $("#modelPort").value = "";
  destination();
};
$("#configure").onclick = () => {
  const select = $("#providerKind");
  select.replaceChildren(new Option("本机 HTTP", "local"));
  for (const item of info.providers) select.add(new Option(item.label, item.id));
  select.value = info.provider;
  destination();
  for (const [key, value] of Object.entries({modelPort:info.modelPort, modelName:info.model,
                                            sttPort:info.sttPort, sttName:info.sttName})) {
    $("#" + key).value = value ?? "";
  }
  $("#settingError").textContent = "";
  $("#settings").showModal();
};
$("#dismiss").onclick = () => $("#settings").close();
$("#save").onclick = async () => {
  const number = key => $(key).value ? Number($(key).value) : null;
  const data = {modelPort:number("#modelPort"), model:$("#modelName").value.trim(),
                sttPort:number("#sttPort"), sttName:$("#sttName").value.trim()};
  data.provider = $("#providerKind").value;
  data.consent = $("#externalConsent").checked;
  data.images = $("#allowImages").checked;
  const id = ++generation;
  busy = true;
  controls();
  $("#save").disabled = true;
  try {
    const updated = await api("settings", data);
    if (generation !== id) return;
    info = updated;
    consent = false;
    endLoop();
    unshare();
    $("#log").replaceChildren();
    $("#intro").hidden = false;
    $("#text").value = $("#latency").textContent = "";
    $("#settings").close();
    busy = false;
    describe();
    state("本次会话设置已保存，尚未测试连接。");
  } catch (error) { $("#settingError").textContent = error.message; }
  finally {
    $("#save").disabled = false;
    if (generation === id) { busy = false; controls(); }
  }
};

function describe() {
    $("#platform").textContent = (info.system === "Darwin" ? "macOS" : info.system) + " · 本机会话";
    const selected = provider();
    $("#provider").textContent = selected ? selected.label + " · " + (info.model || "默认模型") +
      (info.images ? " · 文字与截图外发" : " · 仅文字外发") :
      info.model ? "本机模型 · " + info.model : "本地指令模式 · 未连接模型";
    $("#mode").textContent = preferences ? "模型与服务" : info.auto ? "计划确认" : info.drive ? "逐步确认" : "未启用控制";
    if (info.drive && !preferences) {
      $("#mode").classList.add("live");
      $("#notice").textContent = info.auto ? "确认后自动执行导航计划，逐步验证。Esc 可中断。" :
        "真实输入须逐步确认。模型建议未启用控制。";
    }
    $("#screenInfo").textContent = info.reader ? "共享后输入“找到 搜索”可在本机标记文字。" :
      "本地检测画面变化，提问时取帧。请避开敏感信息。";
    if (info.model) $("#screenInfo").textContent = "提问时截取一帧，开放问题会把画面交给本机模型。";
    if (info.drive) $("#screenInfo").textContent = "请只共享目标窗口。执行前后会采样，共享画面交给已连接的本机视觉模型。";
    if (selected) $("#screenInfo").textContent = info.images ?
      "提问或视觉复核时，截图会发送至 " + selected.host : "此服务仅接收文字，不接收画面。";
    if (!navigator.mediaDevices?.getDisplayMedia) $("#screenInfo").textContent = "浏览器不支持共享屏幕。";

    controls();
    const usage = info.stt ? "录音会发送到指定的本机转写服务。" :
      "浏览器可能将音频发送至厂商的识别服务。";
    $("#consent").textContent = usage + (selected ? "转写后的开放问题会发送至 " + selected.label + "。" : "");
    const available = info.stt ? window.MediaRecorder && navigator.mediaDevices?.getUserMedia : Recognition;
    $("#speechInfo").textContent = available ? usage : "语音输入不可用。";
}

async function init() {
  controls();
  try {
    info = await api("info");
    if (!preferences && info.tray) {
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
    describe();
    if (preferences) {
      $("#mode").textContent = "模型与服务";
      if (info.drive) state("控制服务已固定。切换模型需更改启动参数并重启。");
      else $("#configure").click();
    }
  } catch (error) {
    $("#mode").textContent = "未连接";
    state(error.message);
  }
}
init();
