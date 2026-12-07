export const ASSET_ROOT = "/oc/assets";
export const MANIFEST_NAME = "asset-manifest.json";
export const REQUIRED_GROUPS = Object.freeze([
  "System.ocg", "Graphics.ocg", "Material.ocg", "Objects.ocd", "Decoration.ocd",
  "Sound.ocg", "Experimental.ocf", "Tutorials.ocf",
]);
const OPTIONAL_GROUP = "Music.ocg";
const MIB = 1024 * 1024;
const MAX_GROUP_BYTES = 128 * MIB;
const MAX_ASSET_BYTES = 256 * MIB;
const SHA256 = /^[a-f0-9]{64}$/;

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
  let scenarios = null;
  if (manifest.scenarios !== undefined) {
    if (!Array.isArray(manifest.scenarios) || !manifest.scenarios.every((item) => typeof item === "string")) {
      throw new Error("Invalid scenario list in asset manifest.");
    }
    scenarios = manifest.scenarios;
  }
  return { buildId: manifest.buildId, entries, totalBytes, scenarios };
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

export async function stageAssets(fs, manifest, baseURL, signal, onProgress = () => {}) {
  fs.mkdirTree(ASSET_ROOT);
  const staged = [];
  const skipped = [];
  let completed = 0;
  try {
    for (const entry of manifest.entries) {
      const target = `${ASSET_ROOT}/${entry.path}`;
      const progress = (size) => onProgress(entry.path, completed + size, manifest.totalBytes);
      progress(0);
      signal.throwIfAborted();
      let bytes;
      try {
        const url = new URL(`assets/${manifest.buildId}/${entry.path}`, baseURL);
        const stream = await fetchResource(url, { signal });
        bytes = await readBytes(stream, entry.size, { expected: entry.size, onBytes: progress });
        if (await sha256Hex(bytes) !== entry.sha256) throw new Error("SHA-256 mismatch.");
      } catch (error) {
        signal.throwIfAborted();
        if (entry.required) throw new Error(`${entry.path}: ${error.message}`, { cause: error });
        skipped.push(entry.path);
      }
      signal.throwIfAborted();
      if (bytes && !skipped.includes(entry.path)) {
        staged.push(target);
        fs.writeFile(target, bytes);
        fs.chmod(target, 0o444);
      }
      completed += entry.size;
    }
    return skipped;
  } catch (error) {
    for (const path of staged) {
      if (fs.analyzePath(path).exists) fs.unlink(path);
    }
    throw error;
  }
}
