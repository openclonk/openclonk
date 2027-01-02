import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { setImmediate } from "node:timers/promises";
import { gunzipSync, gzipSync } from "node:zlib";
import { test } from "node:test";
import { ASSET_ROOT, REQUIRED_GROUPS, loadManifest, readBytes, stageAssets, validateManifest } from "./assets.mjs";
import { createProfile, launchArguments, linkedScenarioArguments, linkedScenarioPath, readImport, storeArchive, uniqueArchiveName } from "./profiles.mjs";
import { createFlushQueue, prepareStorage } from "./storage.mjs";

const url = new URL("https://example.test/games/openclonk/");
const hash = (bytes) => createHash("sha256").update(bytes).digest("hex");

test("direct scenario links accept only bundled scenario names", () => {
  assert.equal(linkedScenarioPath("Sandbox"), "/oc/assets/Tutorials.ocf/Sandbox.ocs");
  assert.equal(linkedScenarioPath("TUTORIAL01.ocs"), "/oc/assets/Tutorials.ocf/Tutorial01.ocs");
  for (const name of ["", "Browser.ocs", "../Tutorial01", "Tutorials.ocf/Tutorial01.ocs", null]) {
    assert.equal(linkedScenarioPath(name), null);
  }
});

test("scenario links forward only numeric scenario parameters", () => {
  const params = new URLSearchParams("scenario=Sandbox&player=test&scenpar=Difficulty=4&scenpar=Wind%3D-15");
  assert.deepEqual(linkedScenarioArguments(params), ["--scenpar=Difficulty=4", "--scenpar=Wind=-15"]);
  const invalid = new URLSearchParams();
  for (const value of ["", "--editor", "--config=1", "A=2.3", "B=1=2", "C=2147483648", "D=-2147483649", "E=2 --debug"]) {
    invalid.append("scenpar", value);
  }
  assert.deepEqual(linkedScenarioArguments(invalid), []);
  for (let i = 0; i < 40; ++i) invalid.append("scenpar", "A=1");
  assert.equal(linkedScenarioArguments(invalid).length, 32);
});

function sampleRelease() {
  const groups = [...REQUIRED_GROUPS, "Music.ocg"];
  const data = new Map(groups.map((group, index) => [group, Uint8Array.of(index)]));
  const entries = groups.map((path) => ({
    path, size: data.get(path).length, sha256: hash(data.get(path)), required: path !== "Music.ocg",
  }));
  const index = entries.map(({ path, size, sha256, required }) =>
    `${path}\t${size}\t${sha256}\t${Number(required)}\n`).sort().join("");
  return { data, manifest: { version: 1, buildId: hash(index), entries } };
}

function memoryFiles() {
  const files = new Map();
  return {
    files,
    mkdirTree() {},
    chmod() {},
    writeFile: (path, bytes) => files.set(path, bytes),
    unlink: (path) => files.delete(path),
    analyzePath: (path) => ({ exists: files.has(path) }),
    readdir: (dir) => Array.from(files.keys())
      .filter((path) => path.startsWith(`${dir}/`))
      .map((path) => path.slice(dir.length + 1)),
  };
}

test("the manifest requires case-exact bounded groups with unique paths", () => {
  const { manifest } = sampleRelease();
  assert.equal(validateManifest(manifest).totalBytes, 8);
  for (const bad of [
    { path: "../System.ocg" }, { path: "system.ocg" }, { path: "Graphics.ocg" },
    { path: "%2fSystem.ocg" }, { size: 0 }, { size: 129 * 1024 ** 2 },
    { size: 0.5 }, { required: false }, { sha256: "x".repeat(64) },
  ]) {
    const entries = [{ ...manifest.entries[0], ...bad }, ...manifest.entries.slice(1)];
    assert.throws(() => validateManifest({ ...manifest, entries }));
  }
  assert.throws(() => validateManifest({ ...manifest, entries: manifest.entries.slice(1) }), /missing System/);
});

test("the manifest build ID pins the ordered-independent pack index", async (t) => {
  const { manifest } = sampleRelease();
  let body = { ...manifest, entries: [...manifest.entries].reverse() };
  t.mock.method(globalThis, "fetch", (request) => {
    assert.equal(request.href, new URL("asset-manifest.json", url).href);
    return Promise.resolve(new Response(JSON.stringify(body)));
  });
  const signal = new AbortController().signal;
  assert.equal((await loadManifest(url, signal)).buildId, manifest.buildId);
  body = { ...body, buildId: "0".repeat(64) };
  await assert.rejects(loadManifest(url, signal), /does not match/);
});

test("stream reads enforce bounds and require an exact declared size", async () => {
  await assert.rejects(readBytes(new Response("abc").body, 2, { expected: 2 }), /size limit/);
  await assert.rejects(readBytes(new Response("a").body, 2, { expected: 2 }), /Unexpected download size/);
  assert.deepEqual(await readBytes(new Response("ab").body, 2), Uint8Array.of(97, 98));
});

test("staging validates bytes before publishing, rolls back on failure and skips missing optional music", async (t) => {
  const { data, manifest } = sampleRelease();
  const validated = validateManifest(manifest);
  const fs = memoryFiles();
  let corrupted = "Graphics.ocg";
  const controller = new AbortController();
  t.mock.method(globalThis, "fetch", (request) => {
    const path = request.pathname.split("/").at(-1);
    assert.ok(request.pathname.startsWith(`/games/openclonk/assets/${manifest.buildId}/`));
    if (path === "Music.ocg") return Promise.resolve(new Response(null, { status: 404 }));
    if (path === corrupted) return Promise.resolve(new Response(Uint8Array.of(255)));
    return Promise.resolve(new Response(data.get(path)));
  });
  await assert.rejects(stageAssets(fs, validated, url, controller.signal), /Graphics.ocg: SHA-256/);
  assert.deepEqual([...fs.files], []);
  corrupted = undefined;
  await assert.rejects(stageAssets(fs, validated, url, controller.signal, (path) => {
    if (path === "Graphics.ocg") controller.abort();
  }), { name: "AbortError" });
  assert.deepEqual([...fs.files], []);
  assert.deepEqual(await stageAssets(fs, validated, url, new AbortController().signal), ["Music.ocg"]);
  assert.deepEqual([...fs.files.keys()].sort(), REQUIRED_GROUPS.map((path) => `${ASSET_ROOT}/${path}`).sort());
});

test("interleaved chunks keep independent pack percentages and one byte total", async (t) => {
  const entries = ["Objects.ocd", "Sound.ocg", "Music.ocg"].map((path, i) => ({
    path, size: 4, sha256: hash(Uint8Array.of(1, 2, 3, 4)), required: i < 2,
  }));
  const streams = new Map();
  t.mock.method(globalThis, "fetch", async (request) => {
    const path = request.pathname.split("/").at(-1);
    if (path === "Music.ocg") return new Response(null, { status: 404 });
    return new Response(new ReadableStream({ start(controller) { streams.set(path, controller); } }));
  });
  const latest = new Map();
  let total;
  const loading = stageAssets(memoryFiles(), { entries, buildId: "test", totalBytes: 12 }, url,
    new AbortController().signal, (path, received, size, percent) => {
      latest.set(path, percent);
      total = received;
    });
  await setImmediate();
  const objects = streams.get("Objects.ocd");
  const sound = streams.get("Sound.ocg");
  objects.enqueue(Uint8Array.of(1));
  sound.enqueue(Uint8Array.of(1, 2, 3));
  await setImmediate();
  assert.deepEqual([...latest.values()], [25, 75, null]);
  assert.equal(total, 8);
  objects.enqueue(Uint8Array.of(2, 3, 4));
  await setImmediate();
  assert.deepEqual([...latest.values()], [99, 75, null]);
  objects.close();
  sound.enqueue(Uint8Array.of(4));
  sound.close();
  assert.deepEqual(await loading, ["Music.ocg"]);
  assert.deepEqual([...latest.values()], [100, 100, null]);
  assert.equal(total, 12);
});

test("packs download together, then come from the cache until their content changes", async (t) => {
  const { data, manifest } = sampleRelease();
  const validated = validateManifest(manifest);
  const stored = new Map([["https://localhost/openclonk-packs-v1/old", new Response("old")]]);
  globalThis.caches = { open: async () => ({
    match: async (key) => stored.get(key)?.clone(),
    put: async (key, response) => { stored.set(key, response); },
    keys: async () => [...stored.keys()].map((url) => ({ url })),
    delete: async ({ url }) => stored.delete(url),
  }) };
  t.after(() => { delete globalThis.caches; });
  let requests = [];
  const gate = Promise.withResolvers();
  t.mock.method(globalThis, "fetch", async (request) => {
    requests.push(request.pathname.split("/").at(-1));
    if (requests.length === data.size) gate.resolve();
    await gate.promise;
    return new Response(data.get(request.pathname.split("/").at(-1)));
  });
  const stage = async () => {
    requests = [];
    const fs = memoryFiles();
    let last;
    const completed = new Set();
    assert.deepEqual(await stageAssets(fs, validated, url, new AbortController().signal,
      (path, received, total, percent) => {
        last = received;
        if (percent === 100) completed.add(path);
      }), []);
    assert.equal(completed.size, data.size);
    assert.equal(last, validated.totalBytes);
    for (const [path, bytes] of data) assert.deepEqual(fs.files.get(`${ASSET_ROOT}/${path}`), bytes);
    await setImmediate();
    return requests;
  };
  assert.equal((await stage()).length, data.size);
  assert.equal(stored.size, data.size);
  assert.deepEqual(await stage(), []);
  // A damaged cache entry is downloaded again.
  stored.set(`https://localhost/openclonk-packs-v1/${hash(data.get("Sound.ocg"))}`, new Response("x"));
  assert.deepEqual(await stage(), ["Sound.ocg"]);
});

test("the shell produces a native packed profile and imports it byte for byte", async () => {
  const profile = await createProfile(' Zoë9 "Web" ');
  assert.equal(profile.filename, "Zoë9 -Web-.ocp");
  assert.deepEqual(profile.bytes.subarray(0, 2), Uint8Array.of(0x1e, 0x8c));
  const raw = gunzipSync(Buffer.concat([Buffer.from([0x1f, 0x8b]), profile.bytes.subarray(2)]));
  assert.equal(raw.subarray(204, 214).toString(), "Player.txt");
  assert.equal(raw.subarray(520).toString(), '[Player]\nName="Zo\\303\\253\\071 \\"Web\\""\n\n[Preferences]\nMouse=1\n');
  const imported = await readImport(new File([profile.bytes], profile.filename));
  assert.deepEqual(imported, { ...profile, kind: "player" });
  const fs = memoryFiles();
  assert.equal(storeArchive(fs, imported.kind, imported.filename, imported.bytes), "/oc/user/Zoë9 -Web-.ocp");
  assert.equal(storeArchive(fs, imported.kind, imported.filename, imported.bytes), "/oc/user/Zoë9 -Web--2.ocp");
  assert.deepEqual([...fs.files.values()], [profile.bytes, profile.bytes]);
});

test("archive import rejects malformed streams, unsafe names and the wrong archive type", async () => {
  const { bytes } = await createProfile("Clonk");
  await assert.rejects(readImport(new File([bytes], "../Clonk.ocp")), /filename/);
  await assert.rejects(readImport(new File([bytes], "Clonk.ocs")), /scenario.txt/);
  await assert.rejects(readImport(new File([bytes.subarray(0, -4)], "Clonk.ocp")));
  await assert.rejects(readImport(new File([gzipSync("hello")], "Clonk.ocp")), /C4Group header/);
  await assert.rejects(createProfile("é".repeat(16)), /30 UTF-8 bytes/);
  assert.equal(uniqueArchiveName("Écho.OCP", ".ocp", ["écho.ocp", "écho-2.ocp"]), "Écho-3.ocp");
  assert.throws(() => uniqueArchiveName("COM1.ocp", ".ocp", []), /filename/);
});

test("packed saves retain their bytes and use the engine save folder", async () => {
  const { bytes } = await createProfile("Clonk");
  const gzip = Buffer.concat([Buffer.from([0x1f, 0x8b]), bytes.subarray(2)]);
  const directory = gunzipSync(gzip).subarray(0, 520);
  const core = Buffer.from("[Head]\r\nTitle=Example save\r\n");
  directory.write("Scenario.txt\0", 204, "ascii");
  directory.writeInt32LE(core.length, 204 + 268);
  const packed = new Uint8Array(gzipSync(Buffer.concat([directory, core])));
  const file = await readImport(new File([packed], "Example save.ocs"));
  const fs = memoryFiles();
  const path = storeArchive(fs, file.kind, file.filename, file.bytes);
  assert.equal(path, "/oc/user/Savegames.ocf/Example save.ocs");
  assert.deepEqual(fs.files.get(path), packed);
});

test("launch passes an absolute scenario or save and profile as separate CLI arguments", () => {
  const scenario = "/oc/assets/Tutorials.ocf/Tutorial01.ocs";
  const save = "/oc/user/Savegames.ocf/Week 1/Quick save.ocs";
  const player = "/oc/user/Zoë.ocp";
  assert.deepEqual(launchArguments(scenario, player), ["--nonetwork", scenario, player]);
  assert.deepEqual(launchArguments(save, player), ["--nonetwork", save, player]);
  assert.throws(() => launchArguments("/oc/user/Savegames.ocf/../Injected.ocs", player));
  assert.throws(() => launchArguments(scenario, "/oc/user/other/Invalid.ocp"));
});

test("test sessions create only in-memory directories without locking or mounting browser data", async () => {
  const directories = [];
  const FS = { mkdirTree: (path) => directories.push(path) };
  const storage = await prepareStorage({ FS, IDBFS: {} }, {
    request: () => assert.fail("test session requested a storage lock"),
  }, { temporary: true });
  assert.deepEqual(directories, ["/oc/user", "/oc/tmp", "/oc/user/Savegames.ocf"]);
  assert.match(storage.temporaryReason, /test player/);
  assert.equal(storage.sync, null);
  storage.close();
});

test("persistent storage populates before launch and falls back on denied access", async () => {
  const calls = [];
  const fs = {
    filesystems: { IDBFS: {} },
    mkdirTree: (path) => calls.push(["mkdir", path]),
    readdir: () => [],
    mount: (backend, options, path) => calls.push(["mount", path]),
    unmount: (path) => calls.push(["unmount", path]),
    syncfs: (populate, callback) => { calls.push(["sync", populate]); callback(); },
  };
  const locks = {
    request: async (name, options, acquire) => {
      calls.push(["lock", name, options.ifAvailable]);
      await acquire({});
    },
  };
  const storage = await prepareStorage({ FS: fs }, locks);
  assert.deepEqual(calls, [
    ["mkdir", "/oc/user"], ["mkdir", "/oc/tmp"], ["lock", "openclonk-web-user-v1", true],
    ["mount", "/oc/user"], ["sync", true], ["mkdir", "/oc/user/Savegames.ocf"],
  ]);
  await storage.sync();
  storage.close();
  assert.deepEqual(calls.slice(-2), [["sync", false], ["unmount", "/oc/user"]]);

  const denied = await prepareStorage({ FS: fs }, { request: async (name, options, acquire) => acquire(null) });
  assert.match(denied.temporaryReason, /Another tab/);
  assert.equal(denied.sync, null);
  fs.syncfs = (populate, callback) => callback(new Error("Denied"));
  const failed = await prepareStorage({ FS: fs }, locks);
  assert.equal(failed.temporaryReason, "Denied");
  assert.deepEqual(calls.slice(-3), [
    ["mount", "/oc/user"], ["unmount", "/oc/user"], ["mkdir", "/oc/user/Savegames.ocf"],
  ]);
});

test("filesystem saves coalesce, serialize and can recover after an error", async () => {
  const reports = [];
  const syncs = [];
  const flush = createFlushQueue(() => {
    const sync = Promise.withResolvers();
    syncs.push(sync);
    return sync.promise;
  }, (state) => reports.push(state));
  const first = flush();
  assert.equal(flush(), first);
  await setImmediate();
  assert.equal(syncs.length, 1);
  assert.equal(flush(), first);
  syncs[0].resolve();
  await setImmediate();
  assert.equal(syncs.length, 2);
  syncs[1].reject(new Error("Quota exceeded"));
  assert.equal(await first, false);
  const retry = flush();
  await setImmediate();
  syncs[2].resolve();
  assert.equal(await retry, true);
  assert.deepEqual(reports, ["saving", "saving", "error", "saving", "saved"]);
});
