// Optional integration test. Node 22+, an existing Chrome and Python on PATH.
// No media, speech services, driver or model required.
import {spawn} from "node:child_process";
import {mkdtemp, readFile, rm, writeFile} from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import assert from "node:assert/strict";
import {once} from "node:events";
import {setTimeout as sleep} from "node:timers/promises";

const profile = await mkdtemp(path.join(os.tmpdir(), "airstep-test-"));
const chrome = process.env.CHROME || ({
  darwin:"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
  win32:"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
  linux:"google-chrome"
})[process.platform];
const simulation = !!process.env.AIRSTEP_SIMULATION;
const server = spawn(process.env.PYTHON || (process.platform === "win32" ? "python" : "python3"),
  ["-m", simulation ? "tests.simulated" : process.env.AIRSTEP_VISION ? "tests.vision_server" : "airstep"], {env:{...process.env, PYTHONIOENCODING:"utf-8"}});
const browser = spawn(chrome, ["--headless", "--no-first-run", "--disable-background-networking",
  "--disable-sync", "--mute-audio", "--remote-debugging-port=0", "--user-data-dir=" + profile, "about:blank"]);
browser.stderr.resume();

async function until(check, label) {
  for (let i = 0; i < 100; i++) {
    const result = await check();
    if (result) return result;
    await sleep(80);
  }
  throw Error("Timeout: " + label);
}

try {
  const [line] = await once(server.stdout, "data");
  const url = line.toString().match(/http:\/\/127\.0\.0\.1:\d+\/#\S+/)[0];
  const port = await until(async () => {
    try { return (await readFile(path.join(profile, "DevToolsActivePort"), "utf8")).split("\n")[0]; }
    catch { return false; }
  }, "browser");
  const pages = await (await fetch("http://127.0.0.1:" + port + "/json/list")).json();
  const ws = new WebSocket(pages.find(p => p.type === "page").webSocketDebuggerUrl);
  await once(ws, "open");
  let serial = 0;
  const pending = new Map(), errors = [];
  ws.onmessage = e => {
    const data = JSON.parse(e.data);
    if (data.method === "Runtime.exceptionThrown") errors.push(data.params.exceptionDetails.text);
    if (pending.has(data.id)) {
      pending.get(data.id)(data);
      pending.delete(data.id);
    }
  };
  async function call(method, params = {}) {
    const id = ++serial;
    const response = new Promise(resolve => pending.set(id, resolve));
    ws.send(JSON.stringify({method, id, params}));
    const data = await response;
    assert(!data.error, JSON.stringify(data.error));
    return data.result;
  }
  async function run(expression) {
    const result = await call("Runtime.evaluate", {expression, awaitPromise:true, returnByValue:true});
    assert(!result.exceptionDetails, result.exceptionDetails?.exception?.description);
    return result.result.value;
  }
  await call("Runtime.enable");
  await call("Page.enable");
  await call("Page.addScriptToEvaluateOnNewDocument", {source:`
    window.spoken = [];
    window.SpeechRecognition = class {
      start(){ window.rec = this; this.onstart() }
      abort(){ this.aborted = true }
      stop(){ this.onend() }
      say(text, final){ this.onresult({results:[{0:{transcript:text},isFinal:final}], resultIndex:0}) }
    };
    window.SpeechSynthesisUtterance = class { constructor(text){this.text = text} };
    Object.defineProperty(window, "speechSynthesis", {value:{
      cancel(){window.silenced=true}, getVoices(){return []}, speak(u){spoken.push(u.text); window.lastUtterance=u}
    }});
    navigator.mediaDevices.getDisplayMedia = async () => {
      const canvas = document.createElement("canvas");
      canvas.width = 640; canvas.height = 360;
      function draw() {
        const status = document.querySelector("#state").textContent;
        if (status.includes("获取结果")) {
          canvas.getContext("2d").fillStyle = status.includes("第 1 步") ? "red" : "green";
        }
        const ctx = canvas.getContext("2d");
        ctx.fillRect(0,0,640,360);
        ctx.save();
        ctx.fillStyle="white"; ctx.font="bold 44px sans-serif";
        ctx.fillText("AIRSTEP",100,120); ctx.restore();
      }
      draw();
      window.fake = canvas.captureStream(10);
      setInterval(draw, 80);
      return fake;
    };
  `});
  if (!simulation) {
    await call("Page.navigate", {url:url.replace("/#", "/preferences#")});
    for (let pass = 0; pass < 2; pass++) {
      await until(() => run('document.querySelector("#settings")?.open'), "desktop preferences");
      assert.equal(await run("location.pathname + location.hash"), "/preferences");
      await run('$("#dismiss").click()');
      assert(await run('!$("#text").getClientRects().length && !$("#listen").getClientRects().length && !$("#submit").getClientRects().length'));
      if (!pass) await call("Page.reload");
    }
    console.log("PASS: desktop preferences without command form after dismissal and reload");
  }
  await call("Page.navigate", {url});
  await until(() => run('document.querySelector("#mode")?.textContent === "' +
    (simulation ? "计划确认" : "未启用控制") + '"'), "init");
  for (const width of [1440,1024,768,390,320]) {
    await call("Emulation.setDeviceMetricsOverride", {width,height:900,deviceScaleFactor:1,mobile:false});
    await sleep(120);
    assert(await run("document.documentElement.scrollWidth <= innerWidth"), "overflow " + width);
    if (process.env.SCREEN_DIR) {
      const shot = await call("Page.captureScreenshot", {format:"png"});
      await writeFile(path.join(process.env.SCREEN_DIR, width+".png"), Buffer.from(shot.data,"base64"));
    }
  }
  await run('document.querySelector("#listen").click(); document.querySelector("#allow").click(); rec.say("向下",false)');
  assert.equal(await run('document.querySelectorAll("article").length'),0);
  await run('rec.say("向下滚动。",true)');
  await until(() => run('document.querySelectorAll("article").length === 2'), "text reply");
  assert.match(await run('$("#log").textContent'), /scroll -3/);
  assert(await run('!$("#voice") && !spoken.length'));
  await run('document.querySelector("#share").click()');
  await until(() => run('document.querySelector("video").readyState >= 2'), "synthetic stream");
  await run('ask("屏幕上有什么")');
  assert.match(await run('$("#log").textContent'), /640 × 360/);
  await run('document.querySelector("#listen").click(); window.silenced=false; window.dispatchEvent(new KeyboardEvent("keydown",{key:"Escape"})); rec.say("click",true)');
  await until(() => run('document.querySelector("#state").textContent === "已停止。"'), "stop");
  assert(await run('rec.aborted && fake.getTracks()[0].readyState==="ended" && spoken.length===0'));
  await run('window.dispatchEvent(new KeyboardEvent("keydown",{key:"Escape"}))');
  await until(() => run('document.querySelector("#state").textContent.includes("锁定")'), "lock");
  await run('document.querySelector("#clear").click()');
  await until(() => run('!document.querySelector("#text").disabled'), "reset");
  if (!simulation) {
    await run('$("#configure").click(); $("#providerKind").value="codex"; destination(); $("#save").click()');
    await until(() => run('$("#settingError").textContent.includes("确认")'), "no consent");
    await run('$("#providerKind").value="local"; destination(); $("#save").click()');
    await until(() => run('!$("#settings").open && info.profile===1'), "local settings");
    await run('$("#continuous").click(); $("#listen").click(); $("#allow").click(); rec.say("现在几点了",true)');
    await until(() => run('$("#log").textContent.includes("现在是")'), "first hands-free answer");
    await run('window.prev=rec');
    await until(() => run('rec !== prev'), "hands-free restart");
    await run('rec.say("停止",false)');
    await until(() => run('rec.aborted && !turns && !busy'), "partial stop");
    await run('$("#share").click()');
    await until(() => run('!$("#signal").hidden && $("video").readyState>=2'), "shared");
    await run('ask("click 80 100")');
    await until(() => run('!!$("#log canvas")'), "guide mark");
    if (await run('!!info.reader')) {
      await run('ask("找到 AIRSTEP")');
      await until(() => run('!!$("#log canvas") && $("#log details").textContent.includes("AIRSTEP")'), "OCR");
      console.log("PASS: native Vision read and marked AIRSTEP on synthetic media");
    }
    await run('stop()');
    assert(await run('!$("#log canvas") && $("#signal").hidden && !$("#log details")'));
    console.log("PASS: consent gate, settings reset, hands-free follow-up, partial stop and guide cleanup");
  }
  if (simulation) {
    await run('document.querySelector("#share").click()');
    await until(() => run('document.querySelector("video").readyState >= 2'), "stream");
    await until(() => run('$("#signal").textContent.includes("稳定")'), "steady fixture");
    await run('ask("浏览后续内容")');
    assert.equal(await run('document.querySelector("#confirm").textContent'), "确认整份计划");
    await run('document.querySelector("#confirm").click()');
    await until(() => run('document.querySelector("#log").textContent.includes("确认了 2 步")'), "verification")
      .catch(async e => {console.error(await run('document.body.innerText'), errors); throw e; });
    assert.match(await run('document.querySelector("#log").textContent'), /第二屏/);
    assert.equal(await run('document.querySelectorAll(".trace").length'), 2);
    console.log(await run('Array.from(document.querySelectorAll(".trace"),n=>n.textContent)'));
    console.log("PASS: browser approval, 4 fresh frame requests and verified plan (simulated driver/model)");
    await run('document.querySelector("#listen").click(); window.silenced=false');
    server.stdin.write("stop\n");
    await until(() => run('document.querySelector("#state").textContent === "已停止。"'), "desktop stop");
    assert(await run('rec.aborted && fake.getTracks()[0].readyState==="ended"'));
    console.log("PASS: desktop pipe stop releases simulated microphone and sharing");
  }
  assert.equal(await run("spoken.length"), 0);
  assert.deepEqual(errors, []);
  console.log("PASS: layout, final transcripts, silence, frame capture, cancellation and reset (simulated media)");
  ws.close();
} finally {
  for (const child of [browser, server]) {
    if (child.exitCode === null && child.pid) {
      const closed = once(child, "exit");
      child.kill();
      await closed;
    }
  }
  await rm(profile, {recursive:true, force:true, maxRetries:5});
}
