import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import { createRequire } from "node:module";
import { extname, isAbsolute, join, relative, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const [test, browserName, distribution, playwrightPath, output] = process.argv.slice(2);
if (!["gpu", "audio"].includes(test) || !["chrome", "firefox", "webkit"].includes(browserName) ||
    !distribution || !playwrightPath || !output) {
  throw new Error("Usage: node verify.mjs <gpu|audio> <chrome|firefox|webkit> <distribution> <Playwright package> <evidence directory>");
}
const playwright = createRequire(import.meta.url)(resolve(playwrightPath));
const dist = resolve(distribution);
const evidence = resolve(output);
const origin = "http://127.0.0.1:49180/";
const profile = "Browser Verification";
const timeout = 90_000;
const types = new Map([
  [".html", "text/html"], [".css", "text/css"], [".mjs", "text/javascript"],
  [".json", "application/json"], [".wasm", "application/wasm"],
]);
await mkdir(evidence, { recursive: true });
const shellFiles = [
  "index.html", "style.css", "shell.mjs", "assets.mjs", "profiles.mjs", "storage.mjs",
  "asset-manifest.json", "openclonk.mjs", "openclonk.wasm",
];
const startupFiles = new Map(await Promise.all(shellFiles.map(async (name) =>
  [name, await readFile(join(dist, name))])));
const hash = (buffer) => createHash("sha256").update(buffer).digest("hex");

const report = {
  test, browserName, transport: "Playwright intercepted origin with compiled files",
  wasmSHA256: hash(startupFiles.get("openclonk.wasm")),
  moduleSHA256: hash(startupFiles.get("openclonk.mjs")),
  shellSHA256: hash(startupFiles.get("shell.mjs")),
  assetBuildId: JSON.parse(startupFiles.get("asset-manifest.json").toString("utf8")).buildId,
  result: "failed",
};
const consoleLog = [];
const errors = [];
let browser;
let page;

async function boot() {
  await page.goto(origin);
  await page.waitForFunction(() => ["ready", "error"].includes(document.querySelector("#status").dataset.state),
    undefined, { timeout });
  assert.equal(await page.locator("#status").getAttribute("data-state"), "ready", await page.locator("#status").textContent());
  await page.locator("#player-name").fill(profile);
  await page.locator("#create").click();
  await page.locator('#storage-status[data-state="saved"]').waitFor({ timeout });
  await page.locator("#scenario").selectOption({ value: "/oc/assets/Experimental.ocf/SlimeWorld.ocs" });
}

async function launch(expectedReady) {
  await page.locator("#start").click({ timeout });
  await page.waitForFunction((count) => window.ocTest.ready >= count ||
    document.querySelector("#status").dataset.state === "error", expectedReady, { timeout });
  const state = await page.evaluate(() => window.ocTest);
  assert.equal(state.ready, expectedReady, state.logs.slice(-20).join("\n"));
  assert.equal(await page.locator("#status").getAttribute("data-state"), "running");
}

async function verifyContextLoss() {
  await launch(1);
  const canvas = page.locator("#canvas");
  await canvas.screenshot({ path: join(evidence, "01-before-loss.png"), timeout });
  if (process.env.OC_TEST_FRAME_SAMPLE === "1") {
    report.frameSample = await canvas.evaluate(async (element) => {
      const gl = element.getContext("webgl2");
      const methods = ["drawArrays", "drawElements"];
      const originals = methods.map((name) => gl[name]);
      let drew = false;
      for (const [index, name] of methods.entries()) {
        gl[name] = function (...args) {
          drew = true;
          return originals[index].apply(this, args);
        };
      }
      try {
        const drawingFrames = [];
        const start = await new Promise(requestAnimationFrame);
        while (true) {
          const now = await new Promise(requestAnimationFrame);
          if (drew) drawingFrames.push(now);
          drew = false;
          if (now - start >= 5000) break;
        }
        const intervals = drawingFrames.slice(1).map((time, i) => time - drawingFrames[i]).sort((a, b) => a - b);
        return {
          canvas: [element.width, element.height],
          drawingFrames: drawingFrames.length,
          medianMs: intervals[Math.floor(intervals.length / 2)],
          p95Ms: intervals[Math.floor(intervals.length * 0.95)],
          durationMs: drawingFrames.at(-1) - start,
        };
      } finally {
        for (const name of methods) delete gl[name];
      }
    });
    assert.ok(report.frameSample.drawingFrames > 1, "The WebGL frame probe should observe game draws");
  }
  await page.locator("#save-game").click();
  await page.waitForFunction(() => /Quick save stored/.test(document.querySelector("#file-status").textContent),
    undefined, { timeout });
  const save = await page.locator("#scenario").evaluate((select) =>
    [...select.options].find(({ value }) => value.endsWith("/Browser.ocs"))?.value);
  assert.ok(save, "The launcher should expose the quick save");

  report.context = await page.evaluate(() => {
    const canvas = document.querySelector("#canvas");
    const gl = canvas.getContext("webgl2");
    if (!gl || gl.isContextLost()) throw new Error("No live game WebGL 2 context");
    const debug = gl.getExtension("WEBGL_debug_renderer_info");
    const loss = gl.getExtension("WEBGL_lose_context");
    if (!loss) throw new Error("WEBGL_lose_context is unavailable");
    window.ocTestCanvas = canvas;
    canvas.addEventListener("webglcontextlost", (event) => {
      window.ocTest.loss = {
        trusted: event.isTrusted,
        contextLost: gl.isContextLost(),
        defaultPrevented: event.defaultPrevented,
        status: document.querySelector("#status").textContent,
        time: performance.now(),
      };
    }, { once: true });
    const info = {
      version: gl.getParameter(gl.VERSION),
      renderer: gl.getParameter(debug?.UNMASKED_RENDERER_WEBGL ?? gl.RENDERER),
    };
    loss.loseContext();
    return info;
  });

  await page.waitForFunction(() => window.ocTest.loss && window.ocTest.exits.length, undefined, { timeout: 30_000 });
  const postLoss = await page.evaluate(() => ({
    loss: window.ocTest.loss,
    exits: window.ocTest.exits,
    exitStatusText: window.ocTest.exitStatusText,
    millisecondsUntilExit: window.ocTest.exitTime - window.ocTest.loss.time,
  }));
  report.postLoss = postLoss;
  assert.equal(postLoss.loss.trusted, true);
  assert.equal(postLoss.loss.contextLost, true);
  assert.equal(postLoss.loss.defaultPrevented, true);
  assert.match(postLoss.loss.status, /context lost/i);
  assert.deepEqual(postLoss.exits, [2], "Context loss should take the normal aborted-game shutdown path");
  assert.match(postLoss.exitStatusText, /context (?:was )?lost/i,
    "The exit status should preserve the reason after graphics context loss");
  await page.locator("#reload").click();
  await page.locator('#status[data-state="ready"]').waitFor({ timeout });
  await page.locator("#scenario").selectOption(save);
  await launch(2);
  report.resumed = await page.evaluate(() => {
    const fresh = document.querySelector("#canvas");
    const gl = fresh.getContext("webgl2");
    return {
      replacedCanvas: fresh !== window.ocTestCanvas,
      freshContext: !!gl && !gl.isContextLost(),
      engineResumedSave: window.ocTest.logs.some((line) => /Game resumed/.test(line)),
      exits: window.ocTest.exits,
    };
  });
  assert.deepEqual(report.resumed, { replacedCanvas: true, freshContext: true, engineResumedSave: true, exits: [2] });
  await canvas.screenshot({ path: join(evidence, "02-resumed.png"), timeout });
  await page.locator("#end-game").click();
  await page.waitForFunction(() => window.ocTest.exits.length === 2, undefined, { timeout });
}

async function recordAudio(name) {
  await page.waitForFunction(() => window.ocAudioProbe.complete(), undefined, { timeout: 25_000 });
  const { stats, base64 } = await page.evaluate(() => window.ocAudioProbe.finish());
  report.audio[name] = stats;
  if (base64) await writeFile(join(evidence, `${name}.wav`), Buffer.from(base64, "base64"));
  return stats;
}

async function verifyAudio() {
  report.audio = {};
  report.audio.support = await page.evaluate(() => window.ocAudioProbe.support);
  report.audio.beforeStart = await page.evaluate(() => window.ocAudioProbe.states());
  assert.deepEqual(report.audio.beforeStart, [], "The game should wait for a Start gesture");
  await launch(1);
  report.audio.afterStart = await page.evaluate(() => window.ocAudioProbe.states());
  if (!report.audio.afterStart.length) {
    await page.locator("#audio").click();
    report.audio.enableSoundStatus = await page.locator("#status").textContent();
  }
  assert.ok(report.audio.afterStart.length, "No SDL Web Audio graph connected to the browser destination after Start");
  await page.waitForFunction(() => window.ocAudioProbe.states().includes("running"), undefined, { timeout: 20_000 });
  await page.waitForFunction(() => window.ocTest.logs.some((line) => /Music: .*\.ogg/i.test(line)),
    undefined, { timeout: 20_000 });
  report.audio.musicLog = await page.evaluate(() => window.ocTest.logs.filter((line) => /Music: .*\.ogg/i.test(line)));
  await page.evaluate(() => window.ocAudioProbe.begin(3));
  const music = await recordAudio("01-ogg-music");
  assert.ok(music.nonzeroFrames > music.frames / 3 && music.rms > 0.001, "Expected sustained non-silent PCM");

  await page.locator("#canvas").focus();
  await page.keyboard.press("F3");
  // Natural scenario effects can still play between stretches of silence with music off.
  await page.evaluate(() => window.ocAudioProbe.begin(2));
  const musicOff = await recordAudio("02-music-off");
  assert.ok(musicOff.longestSilence >= musicOff.sampleRate * 0.35, "F3 should remove the sustained music signal");
  await page.evaluate(() => window.ocAudioProbe.begin(7));
  await page.keyboard.down("d");
  for (let i = 0; i < 8; i++) {
    await page.keyboard.press("w", { delay: 140 });
    await page.waitForTimeout(560);
  }
  await page.keyboard.up("d");
  const effects = await recordAudio("03-game-effects");
  assert.ok(effects.nonzeroFrames > 150 && effects.peak > 0.001, "Expected game-effects PCM with music off");

  await page.evaluate(() => window.ocAudioProbe.suspend());
  assert.ok((await page.evaluate(() => window.ocAudioProbe.states())).includes("suspended"));
  await page.locator("#audio").click();
  await page.waitForFunction(() => window.ocAudioProbe.states().includes("running"), undefined, { timeout: 10_000 });
  report.audio.afterEnableSound = await page.evaluate(() => window.ocAudioProbe.states());
  await page.locator("#end-game").click();
  await page.waitForFunction(() => window.ocTest.exits.length === 1, undefined, { timeout });
}

try {
  const launchOptions = browserName === "chrome" ? {
    channel: "chrome",
    args: process.env.OC_REAL_GPU === "1" ? [] : ["--enable-unsafe-swiftshader", "--use-angle=swiftshader"],
    ignoreDefaultArgs: ["--mute-audio"],
  } : {};
  browser = await playwright[browserName === "chrome" ? "chromium" : browserName].launch(launchOptions);
  report.version = browser.version();
  const context = await browser.newContext({ viewport: { width: 1280, height: 900 } });
  page = await context.newPage();
  page.setDefaultTimeout(timeout);
  page.on("console", (message) => consoleLog.push(`${message.type()} ${message.text()}`));
  page.on("pageerror", (error) => errors.push(error.stack ?? error.message));
  await page.route(origin + "**", async (route) => {
    const { pathname } = new URL(route.request().url());
    const path = resolve(dist, "." + (pathname === "/" ? "/index.html" : decodeURIComponent(pathname)));
    const child = relative(dist, path);
    if (child.startsWith("..") || isAbsolute(child)) return route.fulfill({ status: 403 });
    const contentType = types.get(extname(path)) ?? "application/octet-stream";
    const body = startupFiles.get(child);
    await route.fulfill(body ? { body, contentType } : { path, contentType })
      .catch(() => route.fulfill({ status: 404 }));
  });
  await page.addInitScript(() => {
    window.ocTest = { ready: 0, exits: [], logs: [] };
    window.addEventListener("openclonk:ready", () => window.ocTest.ready++);
    window.addEventListener("openclonk:exit", ({ detail }) => {
      window.ocTest.exits.push(detail.status);
      window.ocTest.exitStatusText = document.querySelector("#status").textContent;
      window.ocTest.exitTime = performance.now();
    });
    window.addEventListener("openclonk:log", ({ detail }) => window.ocTest.logs.push(detail.text));
  });
  if (test === "audio") await page.addInitScript({ path: fileURLToPath(new URL("audio-probe.js", import.meta.url)) });
  await boot();
  if (test === "gpu") await verifyContextLoss();
  else await verifyAudio();
  assert.deepEqual(errors, []);
  report.result = "passed";
} catch (error) {
  report.failure = error.stack;
  process.exitCode = 1;
  await page?.screenshot({ path: join(evidence, "failure.png"), timeout: 5_000 }).catch(() => {});
} finally {
  if (page) report.final = await page.evaluate(() => ({
    status: document.querySelector("#status")?.textContent,
    browserSecureContext: isSecureContext,
    ...window.ocTest,
  })).catch(() => null);
  report.pageErrors = errors;
  report.console = consoleLog;
  await writeFile(join(evidence, "report.json"), JSON.stringify(report, null, 2) + "\n");
  console.log(`${browserName} ${report.version ?? ""} ${test}: ${report.result}`);
  if (report.failure) console.error(report.failure);
  await browser?.close();
}
