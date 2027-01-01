import { ASSET_ROOT, readBytes } from "./assets.mjs";

export const USER_ROOT = "/oc/user";
export const SAVE_ROOT = `${USER_ROOT}/Savegames.ocf`;
export const TMP_ROOT = "/oc/tmp";
export const SCENARIOS = Object.freeze([
  { path: "Tutorials.ocf/Tutorial01.ocs", label: "Tutorial 01 · Wandering Wipf" },
  { path: "Tutorials.ocf/Tutorial02.ocs", label: "Tutorial 02 · Bombing Barriers" },
  { path: "Tutorials.ocf/Tutorial03.ocs", label: "Tutorial 03 · Carry & Construct" },
  { path: "Tutorials.ocf/Tutorial04.ocs", label: "Tutorial 04 · Mining Tools" },
  { path: "Tutorials.ocf/Tutorial05.ocs", label: "Tutorial 05 · Robber's Cave" },
  { path: "Tutorials.ocf/Tutorial06.ocs", label: "Tutorial 06 · Power Problems" },
  { path: "Tutorials.ocf/Tutorial07.ocs", label: "Tutorial 07 · Airborne Mining" },
  { path: "Tutorials.ocf/Tutorial08.ocs", label: "Tutorial 08 · Waterworks" },
  { path: "Tutorials.ocf/Sandbox.ocs", label: "Sandbox" },
]);

export function linkedScenarioPath(name) {
  if (!name || !/^[a-z0-9_-]+(?:\.ocs)?$/i.test(name)) return null;
  const canonical = name.toLowerCase().replace(/\.ocs$/, "");
  const scenario = SCENARIOS.find(({ path }) =>
    path.slice(path.lastIndexOf("/") + 1, -4).toLowerCase() === canonical);
  return scenario ? `${ASSET_ROOT}/${scenario.path}` : null;
}

const HEADER_SIZE = 204;
const ENTRY_SIZE = 316;
const GROUP_ID = "RedWolf Design GrpFolder\0";
const LIMITS = {
  player: { extension: ".ocp", core: "player.txt", section: "Player", bytes: 16 * 1024 ** 2 },
  save: { extension: ".ocs", core: "scenario.txt", section: "Head", bytes: 64 * 1024 ** 2 },
};
const encoder = new TextEncoder();
const utf8 = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true });
const legacy = new TextDecoder("windows-1252", { ignoreBOM: true });

function scramble(header) {
  for (let offset = 0; offset < header.length; offset += 3) {
    const first = header[offset];
    header[offset] = header[offset + 2] ^ 237;
    header[offset + 1] ^= 237;
    header[offset + 2] = first ^ 237;
  }
  return header;
}

function decodeName(bytes) {
  try {
    return utf8.decode(bytes);
  } catch {
    return legacy.decode(bytes);
  }
}

function isSafeName(name) {
  return name.length > 0 && name !== "." && name !== ".." &&
    !/[<>:"/\\|?*;\x00-\x1f\x7f]|[ .]$/u.test(name) &&
    !/^(?:con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])(?:\.|$)/iu.test(name);
}

function inspectGroup(bytes, depth = 0) {
  if (depth > 32 || bytes.length < HEADER_SIZE) throw new Error("Invalid C4Group header.");
  const header = scramble(bytes.slice(0, HEADER_SIZE));
  const info = new DataView(header.buffer);
  const minor = info.getInt32(32, true);
  const count = info.getInt32(36, true);
  let content = HEADER_SIZE + count * ENTRY_SIZE;
  if (decodeName(header.subarray(0, GROUP_ID.length)) !== GROUP_ID ||
      info.getInt32(28, true) !== 1 || minor < 0 || minor > 2 ||
      count < 0 || content > bytes.length) {
    throw new Error("Invalid C4Group directory.");
  }

  const entries = new Map();
  const group = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  for (let index = 0; index < count; index++) {
    const offset = HEADER_SIZE + index * ENTRY_SIZE;
    const nameField = bytes.subarray(offset, offset + 260);
    const terminator = nameField.indexOf(0);
    if (terminator <= 0) throw new Error("Invalid C4Group filename.");
    const name = decodeName(nameField.subarray(0, terminator));
    const key = name.toLowerCase();
    const child = group.getInt32(offset + 264, true) !== 0;
    const size = group.getInt32(offset + 268, true);
    if (!isSafeName(name) || entries.has(key) || size < 0 || content + size > bytes.length) {
      throw new Error("Invalid or duplicate C4Group entry.");
    }
    const data = bytes.subarray(content, content + size);
    if (child) inspectGroup(data, depth + 1);
    entries.set(key, { child, data });
    content += size;
  }
  if (content !== bytes.length) throw new Error("Unexpected bytes after C4Group data.");
  return entries;
}

export function uniqueArchiveName(name, extension, existingNames) {
  if (typeof name !== "string" || !name.toLowerCase().endsWith(extension) ||
      !isSafeName(name) || encoder.encode(name).length > 180 || name.length === extension.length) {
    throw new Error(`Choose a valid ${extension} filename.`);
  }
  const existing = new Set(existingNames.map((entry) => entry.toLowerCase()));
  const stem = name.slice(0, -extension.length);
  let candidate = `${stem}${extension}`;
  for (let suffix = 2; existing.has(candidate.toLowerCase()); suffix++) {
    candidate = `${stem}-${suffix}${extension}`;
  }
  return candidate;
}

export async function validateArchive(bytes, kind) {
  const { bytes: limit, core, section } = LIMITS[kind];
  if (bytes.length < 18 || bytes.length > limit ||
      !((bytes[0] === 0x1e && bytes[1] === 0x8c) || (bytes[0] === 0x1f && bytes[1] === 0x8b))) {
    throw new Error("Choose a packed OpenClonk archive within the size limit.");
  }
  // C4Group uses ordinary gzip with an alternate two-byte signature.
  const gzip = new Blob([new Uint8Array([0x1f, 0x8b]), bytes.subarray(2)]);
  const stream = gzip.stream().pipeThrough(new DecompressionStream("gzip"));
  const unpacked = await readBytes(stream, limit * 2);
  const entry = inspectGroup(unpacked).get(core);
  const sectionPattern = new RegExp(`^[ \\t]*\\[${section}\\][ \\t]*\\r?$`, "m");
  if (!entry || entry.child || entry.data.length > 1024 ** 2 ||
      !sectionPattern.test(new TextDecoder().decode(entry.data))) {
    throw new Error(`The archive is missing a valid ${core}.`);
  }
}

function escapePlayerName(name) {
  let quoted = "";
  let afterOctal = false;
  for (const byte of encoder.encode(name)) {
    if (byte === 34 || byte === 92) {
      quoted += "\\" + String.fromCharCode(byte);
      afterOctal = false;
    } else if (byte > 126 || (afterOctal && byte >= 48 && byte <= 57)) {
      quoted += "\\" + byte.toString(8).padStart(3, "0");
      afterOctal = true;
    } else {
      quoted += String.fromCharCode(byte);
      afterOctal = false;
    }
  }
  return quoted;
}

export async function createProfile(name) {
  name = name.trim().normalize("NFC");
  if (!name || /[\p{C}\p{Zl}\p{Zp}<>]/u.test(name) || encoder.encode(name).length > 30) {
    throw new Error("Enter a player name of up to 30 UTF-8 bytes without control characters or angle brackets.");
  }
  const stem = name.replace(/[:"/\\|?*;]/gu, "-").replace(/^[ .]+|[ .]+$/gu, "");
  const filename = `${stem && isSafeName(stem + ".ocp") ? stem : "Player"}.ocp`;
  const core = encoder.encode(`[Player]\nName="${escapePlayerName(name)}"\n\n[Preferences]\nMouse=1\n`);
  const uncompressed = new Uint8Array(HEADER_SIZE + ENTRY_SIZE + core.length);
  const group = new DataView(uncompressed.buffer);
  uncompressed.set(encoder.encode(GROUP_ID));
  group.setInt32(28, 1, true);
  group.setInt32(32, 2, true);
  group.setInt32(36, 1, true);
  scramble(uncompressed.subarray(0, HEADER_SIZE));
  uncompressed.set(encoder.encode("Player.txt"), HEADER_SIZE);
  group.setInt32(HEADER_SIZE + 268, core.length, true);
  uncompressed.set(core, HEADER_SIZE + ENTRY_SIZE);
  const stream = new Blob([uncompressed]).stream().pipeThrough(new CompressionStream("gzip"));
  const bytes = new Uint8Array(await new Response(stream).arrayBuffer());
  bytes.set([0x1e, 0x8c]);
  return { filename, bytes };
}

export async function readImport(file) {
  const kind = file.name.toLowerCase().endsWith(".ocs") ? "save" : "player";
  const { extension, bytes: limit } = LIMITS[kind];
  uniqueArchiveName(file.name, extension, []);
  if (!file.size || file.size > limit) throw new Error("The selected archive exceeds the size limit or is empty.");
  const bytes = new Uint8Array(await file.arrayBuffer());
  await validateArchive(bytes, kind);
  return { kind, bytes, filename: file.name };
}

export function storeArchive(fs, kind, filename, bytes) {
  const directory = kind === "player" ? USER_ROOT : SAVE_ROOT;
  fs.mkdirTree(directory);
  const name = uniqueArchiveName(filename, LIMITS[kind].extension, fs.readdir(directory));
  const path = `${directory}/${name}`;
  try {
    fs.writeFile(path, bytes);
  } catch (error) {
    if (fs.analyzePath(path).exists) fs.unlink(path);
    throw error;
  }
  return path;
}

export function listArchives(fs, kind) {
  const extension = LIMITS[kind].extension;
  const paths = [];
  function visit(directory, depth) {
    for (const name of fs.readdir(directory)) {
      if (!isSafeName(name)) continue;
      const path = `${directory}/${name}`;
      const mode = fs.lstat(path).mode;
      if (fs.isFile(mode) && name.toLowerCase().endsWith(extension)) paths.push(path);
      else if (depth > 0 && fs.isDir(mode)) visit(path, depth - 1);
    }
  }
  visit(kind === "player" ? USER_ROOT : SAVE_ROOT, kind === "player" ? 0 : 8);
  return paths.sort((a, b) => a.localeCompare(b));
}

// Only forward scenario identifiers and signed 32-bit integers, never arbitrary engine options.
export function linkedScenarioArguments(params) {
  const args = [];
  for (const entry of params.getAll("scenpar")) {
    const match = /^([A-Za-z_][A-Za-z0-9_]{0,63})=(-?[0-9]+)$/.exec(entry);
    if (!match) continue;
    const value = Number(match[2]);
    if (value < -2147483648 || value > 2147483647) continue;
    args.push(`--scenpar=${match[1]}=${value}`);
    if (args.length === 32) break;
  }
  return args;
}

export function launchArguments(scenario, player) {
  const bundled = SCENARIOS.some(({ path }) => scenario === `${ASSET_ROOT}/${path}`);
  const savePath = scenario.startsWith(SAVE_ROOT + "/") && scenario.toLowerCase().endsWith(".ocs") &&
    scenario.slice(SAVE_ROOT.length + 1).split("/").every(isSafeName);
  if (!bundled && !savePath) throw new Error("Select a scenario or saved game.");
  const filename = player.slice(USER_ROOT.length + 1);
  if (!player.startsWith(USER_ROOT + "/") || !filename.toLowerCase().endsWith(".ocp") ||
      !isSafeName(filename)) throw new Error("Select or create a player profile.");
  return ["--nonetwork", scenario, player];
}
