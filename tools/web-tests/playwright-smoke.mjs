import assert from "node:assert/strict";
import { createReadStream } from "node:fs";
import { mkdir, readFile, stat, writeFile } from "node:fs/promises";
import http from "node:http";
import https from "node:https";
import { createRequire } from "node:module";
import { basename, extname, isAbsolute, join, relative, resolve } from "node:path";
import { once } from "node:events";
import { fileURLToPath } from "node:url";

const [distribution, browserName = "chrome", output = "./web-test-output"] = process.argv.slice(2);
if (!distribution || !["chrome", "chromium", "firefox", "webkit"].includes(browserName)) {
  throw new Error("Usage: node playwright-smoke.mjs <distribution directory> [chrome|chromium|firefox|webkit] [evidence directory]");
}
const playwright = process.env.OC_PLAYWRIGHT_PACKAGE
  ? createRequire(import.meta.url)(resolve(process.env.OC_PLAYWRIGHT_PACKAGE))
  : createRequire(import.meta.url)("playwright");
const dist = resolve(distribution);
const evidence = resolve(output);
await mkdir(evidence, { recursive: true });
const mime = new Map([
  [".html", "text/html"], [".css", "text/css"], [".mjs", "text/javascript"],
  [".json", "application/json"], [".wasm", "application/wasm"],
]);

function localServer(tls) {
  const serve = async (request, response) => {
    try {
      const url = new URL(request.url, "http://127.0.0.1");
      const path = resolve(dist, "." + decodeURIComponent(url.pathname === "/" ? "/index.html" : url.pathname));
      const child = relative(dist, path);
      if (child.startsWith("..") || isAbsolute(child)) {
        response.writeHead(403).end();
        return;
      }
      const item = await stat(path);
      if (!item.isFile()) {
        response.writeHead(404).end();
        return;
      }
      response.writeHead(200, {
        "Content-Type": mime.get(extname(path)) ?? "application/octet-stream",
        "Content-Length": item.size,
        "Cache-Control": "no-store",
      });
      createReadStream(path).on("error", (error) => response.destroy(error)).pipe(response);
    } catch {
      response.writeHead(404).end();
    }
  };
  return tls ? https.createServer(tls, serve) : http.createServer(serve);
}

const { OC_TEST_TLS_KEY: keyPath, OC_TEST_TLS_CERT: certPath } = process.env;
const tls = keyPath && certPath ? { key: await readFile(keyPath), cert: await readFile(certPath) } : null;
const server = localServer(tls).listen(0, "127.0.0.1");
await once(server, "listening");
const address = `${tls ? "https" : "http"}://127.0.0.1:${server.address().port}/`;
let browser;
let page;
const trace = [];
const failures = [];
const realGpu = process.env.OC_TEST_REAL_GPU === "1";

function watchEngine() {
  window.ocSmoke = { logs: [], ready: 0, exits: [], filesChanged: 0 };
  window.addEventListener("openclonk:log", ({ detail }) => window.ocSmoke.logs.push(detail.text));
  window.addEventListener("openclonk:ready", () => ++window.ocSmoke.ready);
  window.addEventListener("openclonk:exit", ({ detail }) => window.ocSmoke.exits.push(detail.status));
  window.addEventListener("openclonk:files-changed", () => ++window.ocSmoke.filesChanged);
}

// Every engine instance owns one WebAssembly memory. The query collects garbage first.
async function countEngines(target) {
  const session = await target.context().newCDPSession(target);
  const { result } = await session.send("Runtime.evaluate", { expression: "WebAssembly.Memory.prototype" });
  const { objects } = await session.send("Runtime.queryObjects", { prototypeObjectId: result.objectId });
  const count = await session.send("Runtime.callFunctionOn", {
    objectId: objects.objectId, functionDeclaration: "function() { return this.length; }", returnByValue: true,
  });
  await session.detach();
  return count.result.value;
}

try {
  const isChromium = browserName === "chrome" || browserName === "chromium";
  const engine = isChromium ? playwright.chromium : playwright[browserName];
  browser = await engine.launch(isChromium ? {
    ...(browserName === "chrome" ? { channel: "chrome" } : {}),
    args: realGpu ? [] : ["--enable-unsafe-swiftshader", "--use-angle=swiftshader"],
  } : {});
  trace.push(`BROWSER ${browserName} ${browser.version()} ${address}`);
  const context = await browser.newContext({ ignoreHTTPSErrors: !!tls, viewport: { width: 1280, height: 900 } });
  page = await context.newPage();
  page.on("console", (message) => trace.push(`CONSOLE ${message.type()} ${message.text()}`));
  page.on("pageerror", (error) => { failures.push(error.message); trace.push(`ERROR ${error.stack}`); });
  page.on("response", (response) => {
    if (response.status() >= 400 || response.url().endsWith(".wasm")) trace.push(`HTTP ${response.status()} ${response.url()}`);
  });
  await context.addInitScript(watchEngine);
  const maxTextureSize = await page.evaluate(() => {
    const gl = document.createElement("canvas").getContext("webgl2");
    const maxSize = gl?.getParameter(gl.MAX_TEXTURE_SIZE);
    gl?.getExtension("WEBGL_lose_context")?.loseContext();
    return maxSize;
  });
  assert.ok(maxTextureSize, `${browserName} cannot create WebGL 2 on this host`);
  trace.push(`GL_MAX_TEXTURE_SIZE ${maxTextureSize}`);

  // Fail the initial manifest fetch, then use the ordinary Retry UI.
  const badManifest = "**/asset-manifest.json";
  const interruptManifest = (route) => route.abort("failed");
  await page.route(badManifest, interruptManifest);
  await page.goto(address);
  await page.locator("#retry").waitFor({ state: "visible", timeout: 25_000 });
  await page.unroute(badManifest, interruptManifest);
  await page.locator("#retry").click();
  await page.locator('#status[data-state="ready"]').waitFor({ timeout: 60_000 });

  // Use a real origin-scoped profile. A reload must load it from IndexedDB.
  await page.locator("#player-name").fill("Web Smoke Player");
  await page.locator("#create").click();
  await page.waitForFunction(() => [...document.querySelector("#player").options]
    .some((option) => option.value.endsWith(".ocp")), undefined, { timeout: 15_000 });
  const profile = await page.locator("#player").inputValue();
  assert.ok(profile.endsWith(".ocp"));
  await page.waitForFunction(() => /saved|up to date/i.test(document.querySelector("#storage-status").textContent),
    undefined, { timeout: 15000 });
  const downloadWait = page.waitForEvent("download");
  await page.locator("#export").click();
  const download = await downloadWait;
  assert.ok(download.suggestedFilename().endsWith(".ocp"));
  await download.saveAs(join(evidence, basename(download.suggestedFilename())));
  await page.reload();
  await page.locator('#status[data-state="ready"]').waitFor({ timeout: 60_000 });
  await page.locator("#player").selectOption(profile);

  // The menu works while a pack is still loading. Start then waits for it.
  const slow = await browser.newContext({ ignoreHTTPSErrors: !!tls });
  const slowPage = await slow.newPage();
  await slowPage.addInitScript(watchEngine);
  const held = Promise.withResolvers();
  const packs = [];
  slowPage.on("request", (request) => { if (request.url().includes("/assets/")) packs.push(request.url()); });
  await slowPage.route("**/Objects.ocd", async (route) => { await held.promise; await route.continue(); });
  await slowPage.goto(address);
  await slowPage.locator("#player-name").fill("Early Player");
  await slowPage.locator("#create").click();
  await slowPage.locator("#start").click();
  await slowPage.locator("#launcher").waitFor({ state: "hidden" });
  assert.ok(await slowPage.locator("#progress").isVisible());
  await slowPage.locator("#cancel").click();
  await slowPage.locator("#launcher").waitFor({ state: "visible" });
  assert.equal(await slowPage.locator("#status").getAttribute("data-state"), "downloading");
  await slowPage.locator("#start").click();
  held.resolve();
  await slowPage.waitForFunction(() => window.ocSmoke.ready === 1, undefined, { timeout: 120_000 });
  assert.ok(packs.length > 0);
  packs.length = 0;
  await slowPage.reload();
  await slowPage.locator('#status[data-state="ready"]').waitFor({ timeout: 60_000 });
  assert.deepEqual(packs, [], "A second visit must use the cached packs");
  await slow.close();
  trace.push("LOADING menu during download, deferred start and cached second visit passed");

  const scenarioArchive = process.env.OC_SMOKE_SCENARIO_ARCHIVE;
  const requestedScenario = scenarioArchive ? basename(scenarioArchive) :
    (process.env.OC_SMOKE_SCENARIO ?? "Tutorial01.ocs");
  if (scenarioArchive) {
    await page.locator("#import-file").setInputFiles(scenarioArchive);
    await page.waitForFunction((name) => [...document.querySelector("#scenario").options]
      .some((option) => option.value.endsWith("/" + name)), requestedScenario, { timeout: 30_000 });
  }
  const scenario = await page.locator("#scenario").evaluate((select, name) =>
    [...select.options].find((entry) => entry.value.endsWith(name))?.value, requestedScenario);
  assert.ok(scenario, `No scenario matched ${requestedScenario}`);
  await page.locator("#scenario").selectOption(scenario);
  await page.locator("#start").click({ timeout: 120_000 });
  await page.waitForFunction(() => window.ocSmoke.ready || window.ocSmoke.exits.length ||
    document.querySelector("#status").hasAttribute("data-error"), undefined, { timeout: 120_000 });
  let state = await page.evaluate(() => window.ocSmoke);
  assert.equal(state.ready, 1, state.logs.slice(-24).join("\n"));
  assert.ok(state.logs.some((line) => /Player join:.*Web Smoke Player/.test(line)));
  assert.ok(state.logs.some((line) => /0 warnings, 0 errors/.test(line)));
  if (process.env.OC_TEST_LANDSCAPE_SIZE) {
    const size = process.env.OC_TEST_LANDSCAPE_SIZE;
    assert.ok(state.logs.some((line) => line.includes(`Terrain metadata for ${size} uses`)),
      `No terrain metadata log for ${size}`);
  }

  const canvas = page.locator("#canvas");
  await page.waitForTimeout(550);
  await canvas.screenshot({ path: join(evidence, `${browserName}-initial.png`) });
  await canvas.focus();
  await page.keyboard.down("d");
  await page.waitForTimeout(320);
  await page.keyboard.up("d");
  await canvas.click({ position: { x: 500, y: 350 }, delay: 250 });
  await page.setViewportSize({ width: 950, height: 780 });
  await page.waitForTimeout(450);
  await canvas.screenshot({ path: join(evidence, `${browserName}-after-input.png`) });

  state = await page.evaluate(() => window.ocSmoke);
  assert.equal(state.exits.length, 0, state.logs.slice(-24).join("\n"));
  assert.deepEqual(failures, []);
  assert.ok(!state.logs.some((line) => /shader compilation failed|GL_INVALID|Fatal error/i.test(line)));

  await page.locator("#save-game").click({ timeout: 90_000 });
  await page.waitForFunction(() => /Quick save stored/.test(document.querySelector("#file-status").textContent) ||
    document.querySelector("#file-status").hasAttribute("data-error"), undefined, { timeout: 45_000 });
  assert.match(await page.locator("#file-status").textContent(), /Quick save stored/);
  const save = await page.locator("#scenario").evaluate((select) =>
    [...select.options].find((entry) => entry.value.endsWith("/Browser.ocs"))?.value);
  assert.ok(save, "The saved scenario must be available in the launcher");
  await page.locator("#export-file").selectOption(save);
  const saveDownload = page.waitForEvent("download");
  await page.locator("#export").click();
  await (await saveDownload).saveAs(join(evidence, "Browser.ocs"));
  await page.locator("#end-game").click();
  await page.waitForFunction(() => window.ocSmoke.exits.length === 1 ||
    document.querySelector("#status").dataset.state === "error", undefined, { timeout: 45_000 });
  assert.equal(await page.locator("#status").getAttribute("data-state"), "exited",
    await page.locator("#status").textContent());
  trace.push(...(await page.evaluate(() => window.ocSmoke.logs)).map((line) => line.trimEnd()));

  // Back in the launcher, the finished game must be gone from memory, but not the files and the selection.
  await page.locator("#reload").click();
  await page.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
  if (isChromium) assert.equal(await countEngines(page), 1, "The old engine is still in memory");
  assert.equal(await page.locator("#storage-status").getAttribute("data-state"), "available");
  assert.equal(await page.locator("#scenario").inputValue(), scenario);
  assert.equal(await page.locator("#player").inputValue(), profile);
  await page.locator("#scenario").selectOption(save);
  await page.locator("#start").click({ timeout: 120_000 });
  await page.waitForFunction(() => window.ocSmoke.ready || window.ocSmoke.exits.length,
    undefined, { timeout: 120_000 });
  state = await page.evaluate(() => window.ocSmoke);
  assert.equal(state.ready, 1, state.logs.slice(-24).join("\n"));
  assert.ok(state.logs.some((line) => /Game resumed/.test(line)));
  await page.locator("#end-game").click();
  await page.waitForFunction(() => window.ocSmoke.exits.length === 1 ||
    document.querySelector("#status").dataset.state === "error", undefined, { timeout: 45_000 });
  assert.equal(await page.locator("#status").getAttribute("data-state"), "exited",
    await page.locator("#status").textContent());
  assert.deepEqual(failures, []);
  trace.push(...state.logs.map((line) => line.trimEnd()));
  await page.reload();
  await page.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
  await page.locator("#scenario").selectOption(save);
  await page.locator("#player").selectOption(profile);
  if (process.env.OC_TEST_STORAGE_ERRORS === "1") {
    const secondTab = await context.newPage();
    await secondTab.goto(address);
    await secondTab.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
    assert.equal(await secondTab.locator("#storage-status").getAttribute("data-state"), "temporary");
    assert.match(await secondTab.locator("#storage-status").textContent(), /Another tab/);
    assert.equal(await secondTab.locator("#player").inputValue(), "");
    await secondTab.close();

    const limited = await browser.newContext({ ignoreHTTPSErrors: !!tls });
    const limitedPage = await limited.newPage();
    await limitedPage.addInitScript(() => {
      IDBFactory.prototype.open = () => { throw new DOMException("Test storage denial", "SecurityError"); };
    });
    await limitedPage.route("**/Music.ocg", (route) => route.abort("failed"));
    await limitedPage.goto(address);
    await limitedPage.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
    assert.match(await limitedPage.locator("#status").textContent(), /optional music pack could not be loaded/);
    assert.equal(await limitedPage.locator("#storage-status").getAttribute("data-state"), "temporary");
    assert.match(await limitedPage.locator("#storage-status").textContent(), /Test storage denial/);
    await limitedPage.locator("#player-name").fill("Temporary Player");
    await limitedPage.locator("#create").click();
    await limitedPage.locator("#player").locator("option[value$='.ocp']").waitFor({ state: "attached" });
    const temporaryDownload = limitedPage.waitForEvent("download");
    await limitedPage.locator("#export").click();
    assert.equal((await temporaryDownload).suggestedFilename(), "Temporary Player.ocp");
    await limited.close();
    trace.push("STORAGE second-tab lock, denied IndexedDB, temporary profile export and optional music fallback passed");
  }
  if (process.env.OC_TEST_NO_WEBGL === "1") {
    const unsupported = await context.newPage();
    await unsupported.addInitScript(() => {
      const original = HTMLCanvasElement.prototype.getContext;
      HTMLCanvasElement.prototype.getContext = function(type, ...args) {
        return type === "webgl2" ? null : original.apply(this, [type, ...args]);
      };
    });
    await unsupported.goto(address);
    await unsupported.locator('#status[data-state="error"]').waitFor({ state: "visible", timeout: 15_000 });
    assert.match(await unsupported.locator("#status").textContent(), /requires WebGL 2/);
    assert.ok(await unsupported.locator("#retry").isVisible());
    await unsupported.close();
    trace.push("GRAPHICS unavailable WebGL 2 surfaced a launcher error and retry");
  }
  if (process.env.OC_TEST_ENGINE_CAPTURE === "1") {
    const capturePage = await context.newPage();
    const engineSource = await readFile(join(dist, "openclonk.mjs"));
    await capturePage.route("**/openclonk-capture.mjs", (route) =>
      route.fulfill({ body: engineSource, contentType: "text/javascript" }));
    await capturePage.route("**/openclonk.mjs", (route) => route.fulfill({
      contentType: "text/javascript",
      body: `
        import instantiate from "./openclonk-capture.mjs";
        export default async function(options) {
          const engine = await instantiate(options);
          const callMain = engine.callMain;
          engine.callMain = (args) => callMain(["--debug-actions=f60:world:/oc/tmp/landscape.png;f65:quit", ...args]);
          window.ocCaptureEngine = engine;
          return engine;
        }`,
    }));
    // The main tab holds the persistent mount, so this page gets temporary storage.
    await capturePage.goto(address);
    await capturePage.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
    await capturePage.locator("#player-name").fill("Capture Player");
    await capturePage.locator("#create").click();
    await capturePage.locator("#player").locator("option[value$='.ocp']").waitFor({ state: "attached" });
    await capturePage.locator("#scenario").selectOption({ label: "Sandbox" });
    await capturePage.locator("#start").click({ timeout: 120_000 });
    await capturePage.waitForFunction(() => window.ocSmoke.exits.length === 1, undefined, { timeout: 120_000 });
    const capture = await capturePage.evaluate(() => ({
      logs: window.ocSmoke.logs,
      png: Array.from(window.ocCaptureEngine.FS.readFile("/oc/tmp/landscape.png")),
    }));
    assert.ok(capture.logs.some((line) => /OCDEBUG_CAPTURE: mode=world ok=1/.test(line)), capture.logs.join("\n"));
    const png = Buffer.from(capture.png);
    assert.equal(png.subarray(0, 8).toString("hex"), "89504e470d0a1a0a");
    assert.equal(png.readUInt32BE(16), 480);
    assert.equal(png.readUInt32BE(20), 320);
    await writeFile(join(evidence, `${browserName}-engine-capture.png`), png);
    await capturePage.close();
    trace.push("GRAPHICS engine GL readback wrote a 480 × 320 PNG");
  }
  if (process.env.OC_TEST_SCENARIO_LINKS === "1") {
    async function startLink(target, requested, joinedPlayer, testPlayer = false) {
      const link = new URL(address);
      link.searchParams.set("scenario", requested);
      if (testPlayer) link.searchParams.set("player", "test");
      await target.goto(link.href);
      await target.waitForFunction(() => window.ocSmoke.ready || window.ocSmoke.exits.length ||
        document.querySelector("#status").dataset.state === "error", undefined, { timeout: 120_000 });
      const linked = await target.evaluate(() => window.ocSmoke);
      assert.equal(linked.ready, 1, linked.logs.slice(-18).join("\n"));
      assert.ok(linked.logs.some((line) => line.includes("Player join:") && line.includes(`"${joinedPlayer}"`)));
      assert.ok(linked.logs.some((line) => line.includes("Game started.")));
    }
    const fresh = await browser.newContext({ ignoreHTTPSErrors: !!tls });
    await fresh.addInitScript(watchEngine);
    const freshTab = await fresh.newPage();
    await freshTab.addInitScript({ path: fileURLToPath(new URL("audio-probe.js", import.meta.url)) });
    await startLink(freshTab, "Sandbox", "Player");
    assert.match(await freshTab.locator("#scenario").inputValue(), /Tutorials\.ocf\/Sandbox\.ocs$/);
    if (await freshTab.evaluate(() => window.ocAudioProbe.support.scriptProcessor === "function")) {
      await freshTab.locator("#audio").click();
      await freshTab.waitForFunction(() => window.ocAudioProbe.states().includes("running"),
        undefined, { timeout: 15_000 });
    }
    await freshTab.locator("#end-game").click();
    await freshTab.locator('#status[data-state="exited"]').waitFor({ timeout: 45_000 });
    await freshTab.locator("#reload").click();
    await freshTab.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
    assert.match(await freshTab.locator("#player").inputValue(), /\/Player\.ocp$/);
    assert.equal(await freshTab.evaluate(() => window.ocSmoke.ready), 0);
    await fresh.close();

    await startLink(page, "Sandbox", "Test Player", true);
    assert.equal(await page.locator("#storage-status").getAttribute("data-state"), "temporary");
    assert.equal(await page.locator("#player option").count(), 1);
    await page.locator("#end-game").click();
    await page.locator('#status[data-state="exited"]').waitFor({ timeout: 45_000 });

    await startLink(page, "Tutorial01.ocs", "Web Smoke Player");
    assert.match(await page.locator("#scenario").inputValue(), /Tutorials\.ocf\/Tutorial01\.ocs$/);
    await page.locator("#end-game").click();
    await page.locator('#status[data-state="exited"]').waitFor({ timeout: 45_000 });
    await page.goto(new URL("?scenario=../Sandbox", address).href);
    await page.locator('#status[data-state="ready"]').waitFor({ timeout: 90_000 });
    assert.match(await page.locator("#status").textContent(), /Unknown scenario in this link/);
    assert.equal(await page.evaluate(() => window.ocSmoke.ready), 0);
    trace.push("LINKS auto-started new Sandbox and Tutorial01 games, reused or created a player, and rejected a path");
  }
  process.stdout.write(`${browserName} ${browser.version()}: manifest retry, profile download/reload, ${requestedScenario} player join, input, resize, quick-save, restart, resume and shutdown passed\n`);
} catch (error) {
  trace.push(`FAIL ${error.stack}`);
  if (page) {
    const snapshot = await page.evaluate(() => ({ status: document.querySelector("#status")?.textContent, smoke: window.ocSmoke }))
      .catch(() => null);
    if (snapshot) trace.push(JSON.stringify(snapshot, null, 2));
    await page.screenshot({ path: join(evidence, `${browserName}-failure.png`) }).catch(() => {});
  }
  process.exitCode = 1;
  process.stderr.write(`${error.message}\n`);
} finally {
  await writeFile(join(evidence, `${browserName}.log`), trace.join("\n") + "\n");
  await browser?.close();
  server.close();
}
