export const ASSET_ROOT = "/oc/assets";
const CACHE_NAME = "openclonk-packs-v1";
export const MANIFEST_NAME = "asset-manifest.json";
export const REQUIRED_GROUPS = Object.freeze([
  "System.ocg", "Graphics.ocg", "Material.ocg", "Objects.ocd", "Decoration.ocd",
  "Sound.ocg", "Tutorials.ocf",
]);
const OPTIONAL_GROUP = "Music.ocg";
const MIB = 1024 * 1024;
const MAX_GROUP_BYTES = 128 * MIB;
const MAX_ASSET_BYTES = 256 * MIB;
const SHA256 = /^[a-f0-9]{64}$/;
// The smallest module with a WebAssembly try block, as the engine uses for C++ exceptions.
const EXCEPTIONS_PROBE = Uint8Array.of(0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11);

export function supportsWasmExceptions() {
  return Boolean(globalThis.WebAssembly?.validate(EXCEPTIONS_PROBE));
}

export function validateManifest(manifest) {
  if (!manifest || manifest.version !== 1 || typeof manifest.buildId !== "string" ||
      !SHA256.test(manifest.buildId) || !Array.isArray(manifest.entries)) {
    throw new Error("Unsupported asset manifest.");
  }
  if (manifest.entries.length > REQUIRED_GROUPS.length + 1) {
    throw new Error("Too many asset groups.");
  }
  const seen = new Set();
  let totalBytes = 0;
  const entries = manifest.entries.map((entry) => {
    const { path, size, sha256, required } = entry ?? {};
    const isRequired = REQUIRED_GROUPS.includes(path);
    if (!isRequired && path !== OPTIONAL_GROUP) {
      throw new Error("Unknown or unsafe asset path.");
    }
    if (seen.has(path) || required !== isRequired || !Number.isSafeInteger(size) ||
        size <= 0 || size > MAX_GROUP_BYTES || typeof sha256 !== "string" || !SHA256.test(sha256)) {
      throw new Error(`Invalid manifest entry for ${path}.`);
    }
    seen.add(path);
    totalBytes += size;
    return { path, size, sha256, required };
  });
  for (const group of REQUIRED_GROUPS) {
    if (!seen.has(group)) throw new Error(`The manifest is missing ${group}.`);
  }
  if (totalBytes > MAX_ASSET_BYTES) throw new Error("Asset download exceeds the size limit.");
  return { buildId: manifest.buildId, entries, totalBytes };
}

async function checkBuildId({ buildId, entries }) {
  const sorted = entries.slice().sort((a, b) => a.path < b.path ? -1 : a.path > b.path ? 1 : 0);
  const index = sorted.map(({ path, size, sha256, required }) =>
    `${path}\t${size}\t${sha256}\t${Number(required)}\n`).join("");
  if (await sha256Hex(new TextEncoder().encode(index)) !== buildId) {
    throw new Error("Asset manifest build ID does not match its entries.");
  }
}

export async function sha256Hex(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
  return Array.from(digest, (byte) => byte.toString(16).padStart(2, "0")).join("");
}

export async function readBytes(stream, limit, { expected, onBytes = () => {} } = {}) {
  if (!stream) throw new Error("The response has no body.");
  const reader = stream.getReader();
  const chunks = [];
  const expectedBytes = expected === undefined ? null : new Uint8Array(expected);
  let received = 0;
  try {
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      if (received + value.byteLength > limit) throw new Error("Download exceeds its size limit.");
      if (expectedBytes) expectedBytes.set(value, received);
      else chunks.push(value);
      received += value.byteLength;
      onBytes(received);
    }
    if (expectedBytes) {
      if (received !== expected) throw new Error("Unexpected download size.");
      return expectedBytes;
    }
    const bytes = new Uint8Array(received);
    let offset = 0;
    for (const chunk of chunks) {
      bytes.set(chunk, offset);
      offset += chunk.byteLength;
    }
    return bytes;
  } catch (error) {
    await reader.cancel().catch(() => {});
    throw error;
  } finally {
    reader.releaseLock();
  }
}

async function fetchResource(url, options) {
  const response = await fetch(url, { ...options, redirect: "error", credentials: "same-origin" });
  if (!response.ok) throw new Error(`HTTP ${response.status}`);
  return response.body;
}

export async function loadManifest(baseURL, signal) {
  const body = await fetchResource(new URL(MANIFEST_NAME, baseURL), { signal, cache: "no-cache" });
  const bytes = await readBytes(body, 16 * 1024);
  const manifest = validateManifest(JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes)));
  await checkBuildId(manifest);
  return manifest;
}

// Packs are kept by content hash, so a new release only downloads what changed.
// The cache is an optimization: browsers may deny, fill up or clear it.
async function openPackCache() {
  let cache;
  try {
    cache = await globalThis.caches?.open(CACHE_NAME);
  } catch (error) {
    console.warn("Game files cannot be cached", error);
  }
  const key = (entry) => new URL(`/${CACHE_NAME}/${entry.sha256}`, globalThis.location?.href ?? "https://localhost").href;
  const writes = [];
  return {
    async read(entry) {
      try {
        const response = await cache?.match(key(entry));
        if (!response) return null;
        const bytes = new Uint8Array(await response.arrayBuffer());
        return bytes.length === entry.size && await sha256Hex(bytes) === entry.sha256 ? bytes : null;
      } catch {
        return null;
      }
    },
    write(entry, bytes) {
      if (cache) writes.push(cache.put(key(entry), new Response(bytes)));
    },
    async finish(entries) {
      const failed = (await Promise.allSettled(writes)).find(({ status }) => status === "rejected");
      if (failed) console.warn("Some game files were not cached", failed.reason);
      if (!cache) return;
      const current = new Set(entries.map(key));
      for (const request of await cache.keys()) {
        if (!current.has(request.url)) await cache.delete(request);
      }
    },
  };
}

// Loads all packs at once. Resolves to the optional packs that were unavailable.
export async function stageAssets(fs, manifest, baseURL, signal, onProgress = () => {}) {
  fs.mkdirTree(ASSET_ROOT);
  const cache = await openPackCache();
  const failure = new AbortController();
  const stop = AbortSignal.any([signal, failure.signal]);
  const staged = [];
  const skipped = [];
  let received = 0;

  async function download(entry, progress) {
    const url = new URL(`assets/${manifest.buildId}/${entry.path}`, baseURL);
    const stream = await fetchResource(url, { signal: stop });
    const bytes = await readBytes(stream, entry.size, { expected: entry.size, onBytes: progress });
    if (await sha256Hex(bytes) !== entry.sha256) throw new Error("SHA-256 mismatch.");
    cache.write(entry, bytes);
    return bytes;
  }

  async function stage(entry) {
    let previous = 0;
    const progress = (size, percent = Math.min(99, Math.floor(100 * size / entry.size))) => {
      received += size - previous;
      previous = size;
      onProgress(entry.path, received, manifest.totalBytes, percent);
    };
    progress(0);
    try {
      stop.throwIfAborted();
      const bytes = await cache.read(entry) ?? await download(entry, progress);
      stop.throwIfAborted();
      const target = `${ASSET_ROOT}/${entry.path}`;
      staged.push(target);
      fs.writeFile(target, bytes);
      fs.chmod(target, 0o444);
    } catch (error) {
      stop.throwIfAborted();
      if (entry.required) {
        failure.abort(new Error(`${entry.path}: ${error.message}`, { cause: error }));
        throw failure.signal.reason;
      }
      skipped.push(entry.path);
      progress(entry.size, null);
      return;
    }
    // Only mark a pack complete after verification and staging.
    progress(entry.size, 100);
  }

  // Wait for every pack to settle, so that none is written after the rollback.
  await Promise.allSettled(manifest.entries.map(stage));
  if (stop.aborted) {
    for (const path of staged) {
      if (fs.analyzePath(path).exists) fs.unlink(path);
    }
    throw stop.reason;
  }
  void cache.finish(manifest.entries).catch((error) => console.warn("Old game files were not removed", error));
  return skipped;
}
