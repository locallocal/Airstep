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
  ["-m", simulation ? "tests.simulated" : "airstep"], {env:{...process.env, PYTHONIOENCODING:"utf-8"}});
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
  if (process.env.CHECK_LOCAL_VOICE) {
    // Exercise synthesis without recognition, networking or speaker output.
    await call("Page.navigate", {url: new URL(url).origin});
    await until(() => run('document.readyState === "complete" && !!document.querySelector("#voice")'), "page");
    await run("speechSynthesis.getVoices().length");
    await sleep(500);
    const local = await call("Runtime.evaluate", {userGesture:true, awaitPromise:true, returnByValue:true,
      expression:`new Promise(resolve => {
        const voice = speechSynthesis.getVoices().find(v => v.localService && /^zh[-_]CN/i.test(v.lang));
        if (!voice) return resolve("no local zh-CN voice");
        const u = new SpeechSynthesisUtterance("你好，我是桌面助手。");
        u.voice = voice;
        u.lang = voice.lang;
        u.onend = () => resolve("onend " + voice.lang);
        u.onerror = e => resolve(e.error);
        speechSynthesis.speak(u);
        setTimeout(() => {speechSynthesis.cancel(); resolve("timeout")}, 6000);
      })`});
    console.log("Browser local voice, muted:", local.result?.value);
    await call("Page.navigate", {url:"about:blank"});
    await until(() => run('location.href==="about:blank"'), "reset page");
  }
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
      cancel(){window.silenced=true}, getVoices(){return []}, speak(u){spoken.push(u.text)}
    }});
    navigator.mediaDevices.getDisplayMedia = async () => {
      const canvas = document.createElement("canvas");
      canvas.width = 640; canvas.height = 360;
      window.fake = canvas.captureStream(10);
      setInterval(() => {
        const status = document.querySelector("#state").textContent;
        if (status.includes("获取结果")) {
          canvas.getContext("2d").fillStyle = status.includes("第 1 步") ? "red" : "green";
        }
        canvas.getContext("2d").fillRect(0,0,640,360);
      }, 80);
      canvas.getContext("2d").fillRect(0,0,640,360);
      return fake;
    };
  `});
  await call("Page.navigate", {url});
  await until(() => run('document.querySelector("#mode")?.textContent === "' +
    (simulation ? "计划确认" : "仅预演") + '"'), "init");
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
  await until(() => run('spoken.length === 1'), "spoken reply");
  assert.match(await run('spoken[0]'), /向下滚动 3 格/);
  await run('document.querySelector("#share").click()');
  await until(() => run('document.querySelector("video").readyState >= 2'), "synthetic stream");
  await run('ask("屏幕上有什么")');
  assert.match(await run('spoken.at(-1)'), /640 × 360/);
  await run('document.querySelector("#listen").click(); window.silenced=false; window.dispatchEvent(new KeyboardEvent("keydown",{key:"Escape"})); rec.say("click",true)');
  await until(() => run('document.querySelector("#state").textContent === "已停止。"'), "stop");
  assert(await run('rec.aborted && silenced && fake.getTracks()[0].readyState==="ended" && spoken.length===2'));
  await run('window.dispatchEvent(new KeyboardEvent("keydown",{key:"Escape"}))');
  await until(() => run('document.querySelector("#state").textContent.includes("锁定")'), "lock");
  await run('document.querySelector("#clear").click()');
  await until(() => run('!document.querySelector("#text").disabled'), "reset");
  if (simulation) {
    await run('document.querySelector("#share").click()');
    await until(() => run('document.querySelector("video").readyState >= 2'), "stream");
    await run('ask("浏览后续内容")');
    assert.equal(await run('document.querySelector("#confirm").textContent'), "确认整份计划");
    await run('document.querySelector("#confirm").click()');
    await until(() => run('document.querySelector("#log").textContent.includes("确认了 2 步")'), "verification")
      .catch(async e => {console.error(await run('document.body.innerText'), errors); throw e; });
    assert.match(await run('document.querySelector("#log").textContent'), /第二屏/);
    console.log("PASS: browser approval, 4 fresh frame requests and verified plan (simulated driver/model)");
    await run('document.querySelector("#listen").click(); window.silenced=false');
    server.stdin.write("stop\n");
    await until(() => run('document.querySelector("#state").textContent === "已停止。"'), "desktop stop");
    assert(await run('rec.aborted && silenced && fake.getTracks()[0].readyState==="ended"'));
    console.log("PASS: desktop pipe stop releases simulated microphone, speech and sharing");
  }
  assert.deepEqual(errors, []);
  console.log("PASS: layout, final transcripts, TTS, frame capture, cancellation and reset (simulated media)");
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
