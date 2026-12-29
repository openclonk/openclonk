import { ASSET_ROOT, loadManifest, stageAssets } from "./assets.mjs";
import { createFlushQueue, prepareStorage } from "./storage.mjs";
import { SCENARIOS, createProfile, launchArguments, linkedScenarioPath, listArchives, readImport, storeArchive } from "./profiles.mjs";

const byId = (id) => document.getElementById(id);
const canvas = byId("canvas");
const status = byId("status");
const storageStatus = byId("storage-status");
const fileStatus = byId("file-status");
const progress = byId("progress");
const packProgress = byId("pack-progress");
const scenario = byId("scenario");
const player = byId("player");
const exportFile = byId("export-file");
const importFile = byId("import-file");
const baseURL = new URL(".", import.meta.url);
const bundled = SCENARIOS.map(({ path, label }) => [`${ASSET_ROOT}/${path}`, label]);
const RETURN_KEY = "openclonk-return";
const graphicsLossMessage = "Graphics context lost. Return to the launcher to resume your last save.";
let module;
let loading;
let flush = () => Promise.resolve(false);
let activeStorage;
let state = "loading";
let editing = false;
let skippedMusic = false;
let startRequested = false;
let readyMessage = "";
let graphicsContextLost = false;
const launchParams = new URL(location.href).searchParams;
const returned = takeSelection();
// The page reloads on the way back to the launcher. That must not start the linked game again.
let linkedScenarioName = returned ? null : launchParams.get("scenario");

function setStatus(next, message) {
  state = next;
  status.dataset.state = next;
  status.toggleAttribute("data-error", next === "error");
  status.textContent = message;
}

function setStorageStatus(next, message) {
  storageStatus.dataset.state = next;
  storageStatus.toggleAttribute("data-error", next === "error");
  storageStatus.textContent = message;
}

function setFileStatus(message, error = false) {
  fileStatus.toggleAttribute("data-error", error);
  fileStatus.textContent = message;
}

function emit(name, detail) {
  window.dispatchEvent(new CustomEvent(`openclonk:${name}`, { detail }));
}

function filename(path) {
  return path.slice(path.lastIndexOf("/") + 1);
}

function replaceOptions(select, entries, emptyLabel) {
  const current = select.value;
  select.replaceChildren(...entries.map(([path, label]) => new Option(label, path)));
  if (!entries.length) select.add(new Option(emptyLabel, ""));
  if (entries.some(([path]) => path === current)) select.value = current;
}

function takeSelection() {
  try {
    const selection = JSON.parse(sessionStorage.getItem(RETURN_KEY));
    sessionStorage.removeItem(RETURN_KEY);
    return selection;
  } catch {
    return null;
  }
}

function selectIfAvailable(select, value) {
  if ([...select.options].some((option) => option.value === value)) select.value = value;
}

function canEdit() {
  const inMenu = !startRequested && byId("game").hidden && byId("reload").hidden;
  return Boolean(module) && !editing && !byId("reload").disabled && (inMenu || state === "exited");
}

function canStart() {
  return canEdit() && (state === "downloading" || state === "ready") && Boolean(player.value);
}

function updateControls() {
  byId("start").disabled = !canStart();
  byId("create").disabled = !canEdit();
  importFile.disabled = !canEdit();
  byId("export").disabled = !exportFile.value;
}

function refreshFiles() {
  const players = listArchives(module.FS, "player");
  const saves = listArchives(module.FS, "save");
  const playerOptions = players.map((path) => [path, filename(path)]);
  const saveOptions = saves.map((path) => [path, `Save · ${path.split("/").slice(4).join("/")}`]);
  replaceOptions(player, playerOptions, "Create or import a player");
  replaceOptions(scenario, [...bundled, ...saveOptions]);
  replaceOptions(exportFile, [...playerOptions, ...saveOptions], "No files available");
  updateControls();
}

function waitForStartup(promise, signal) {
  return new Promise((resolve, reject) => {
    const cancel = () => reject(signal.reason);
    signal.addEventListener("abort", cancel, { once: true });
    if (signal.aborted) cancel();
    promise.then(resolve, reject).finally(() => signal.removeEventListener("abort", cancel));
  });
}

function checkBrowser() {
  if (!window.isSecureContext || !globalThis.crypto?.subtle) {
    throw new Error("Serve OpenClonk over HTTPS or from localhost.");
  }
  const probe = document.createElement("canvas").getContext("webgl2");
  if (!probe) throw new Error("OpenClonk requires WebGL 2. Enable hardware acceleration and retry.");
  probe.getExtension("WEBGL_lose_context")?.loseContext();
}

function showMenu() {
  startRequested = false;
  byId("launcher").hidden = false;
  byId("files").hidden = !module;
  byId("cancel").textContent = "Cancel loading";
  updateControls();
}

// The menu only needs the engine's file system. The game files load behind it.
async function boot() {
  if (loading) return;
  const linkedPath = linkedScenarioPath(linkedScenarioName);
  const testPlayer = Boolean(linkedPath) && launchParams.get("player") === "test";
  graphicsContextLost = false;
  byId("files").hidden = true;
  byId("launcher").hidden = linkedScenarioName !== null;
  replaceOptions(scenario, bundled);
  replaceOptions(player, [], "Loading players…");
  updateControls();
  await load("loading", "Loading the game engine…", async (signal) => {
    checkBrowser();
    const { default: createModule } = await waitForStartup(import("./openclonk.mjs"), signal);
    const instance = await waitForStartup(createModule({
      canvas,
      noInitialRun: true,
      locateFile: (path) => new URL(path, baseURL).href,
      print: (text) => console.info(text),
      printErr: (text) => console.error(text),
      onAbort: (reason) => {
        if (module && (state === "starting" || state === "running")) {
          stopWithError(`The engine stopped: ${reason}`);
        }
      },
    }), signal);
    if (!instance.FS || typeof instance.callMain !== "function") {
      throw new Error("The engine must export FS and callMain.");
    }
    const preparedStorage = await prepareStorage(instance, navigator.locks, { temporary: testPlayer });
    if (signal.aborted) await preparedStorage.close();
    signal.throwIfAborted();

    module = instance;
    activeStorage = preparedStorage;
    flush = createFlushQueue(preparedStorage.sync, (next, error) => {
      if (next === "saving") setStorageStatus(next, "Saving to browser storage…");
      if (next === "saved") setStorageStatus(next, "Saved to browser storage.");
      if (next === "error") setStorageStatus(next, `Browser save failed. Download your files. ${error.message ?? error}`);
    });
    if (preparedStorage.temporaryReason) {
      setStorageStatus("temporary", `Temporary storage. Download your files before reloading. ${preparedStorage.temporaryReason}`);
    } else {
      setStorageStatus("available", "Browser storage is available.");
    }
    byId("sync").disabled = !preparedStorage.sync;
    wireEngine(instance);
    byId("reload").hidden = true;
    byId("reload").disabled = false;
    refreshFiles();
    selectIfAvailable(scenario, returned?.scenario);
    selectIfAvailable(player, returned?.player);
    updateControls();
  });
  if (!module) {
    byId("launcher").hidden = true;
    return;
  }

  readyMessage = linkedScenarioName !== null && !linkedPath
    ? "Unknown scenario in this link. Choose a scenario to start." : "Ready to play.";
  linkedScenarioName = null;
  const downloaded = loadGameFiles();
  if (linkedPath) {
    scenario.value = linkedPath;
    if (!player.value) {
      await addArchive(async () => ({ kind: "player", ...await createProfile(testPlayer ? "Test Player" : "Player") }));
    }
  }
  showMenu();
  if (linkedPath) startGame();
  await downloaded;
}

function showPackProgress(entries) {
  const labels = new Map();
  packProgress.replaceChildren(...entries.map(({ path }) => {
    const row = document.createElement("li");
    const label = document.createElement("span");
    label.textContent = "0%";
    row.append(path, label);
    labels.set(path, label);
    return row;
  }));
  packProgress.hidden = false;
  return (path, received, total, percent) => {
    progress.max = total;
    progress.value = received;
    const label = labels.get(path);
    const text = percent === null ? "Skipped" : `${percent}%`;
    if (label.textContent !== text) label.textContent = text;
  };
}

async function loadGameFiles() {
  await load("downloading", "Loading game files…", async (signal) => {
    const manifest = await loadManifest(baseURL, signal);
    status.dataset.buildId = manifest.buildId;
    const skipped = await stageAssets(module.FS, manifest, baseURL, signal, showPackProgress(manifest.entries));
    skippedMusic = skipped.length > 0;
    setStatus("ready", skippedMusic ? `${readyMessage} The optional music pack could not be loaded.` : readyMessage);
  });
  if (!startRequested) updateControls();
  else if (state === "ready") launch();
  else showMenu();
}

async function load(next, message, work) {
  if (loading) return;
  loading = new AbortController();
  const { signal } = loading;
  byId("cancel").hidden = false;
  byId("retry").hidden = true;
  progress.hidden = false;
  progress.removeAttribute("value");
  setStatus(next, message);
  updateControls();
  try {
    await work(signal);
  } catch (error) {
    if (signal.aborted) setStatus("cancelled", "Loading cancelled.");
    else {
      console.error(error);
      setStatus("error", `Could not load OpenClonk. ${error.message ?? error}`);
    }
    byId("retry").hidden = false;
  } finally {
    loading = undefined;
    byId("cancel").hidden = true;
    progress.hidden = true;
    packProgress.hidden = true;
  }
}

function wireEngine(instance) {
  instance.onOpenClonkReady = () => {
    if (state !== "starting") return;
    byId("save-game").disabled = false;
    byId("end-game").disabled = false;
    setStatus("running", skippedMusic ? "Game running without the optional music pack." : "Game running.");
    emit("ready", {});
  };
  instance.onOpenClonkFilesChanged = () => {
    refreshFiles();
    const saved = flush();
    emit("files-changed", {});
    return saved;
  };
  instance.onOpenClonkExit = (code) => {
    if (state !== "starting" && state !== "running") return;
    showExitControls();
    if (graphicsContextLost) setStatus("exited", graphicsLossMessage);
    else if (code === 1) setStatus("error", "The engine was unable to start or complete the game.");
    else setStatus("exited", "Game ended.");
    refreshFiles();
    void flush();
    emit("exit", { status: code });
  };
  instance.onOpenClonkLog = (text) => emit("log", { text: String(text) });
}

function showExitControls() {
  byId("game").hidden = true;
  byId("save-game").disabled = true;
  byId("end-game").disabled = true;
  byId("reload").hidden = false;
  if (document.fullscreenElement === canvas) void document.exitFullscreen().catch(() => {});
}

function stopWithError(message) {
  showExitControls();
  setStatus("error", message);
  updateControls();
}

function resumeAudio(reportUnavailable = false) {
  if (typeof module?._OpenClonkWebResumeAudio !== "function") {
    if (reportUnavailable) setStatus(state, "The engine has not opened an audio device.");
    return;
  }
  try {
    if (!module._OpenClonkWebResumeAudio() && reportUnavailable) {
      setStatus(state, "The engine has not opened an audio device.");
    }
  } catch (error) {
    console.warn("Unable to resume game audio", error);
  }
}

async function addArchive(work) {
  if (!canEdit()) return;
  editing = true;
  updateControls();
  setFileStatus("");
  try {
    const { kind, filename: name, bytes } = await work();
    const path = storeArchive(module.FS, kind, name, bytes);
    refreshFiles();
    (kind === "player" ? player : scenario).value = path;
    exportFile.value = path;
    setFileStatus(`Added ${filename(path)}.`);
    await flush();
  } catch (error) {
    setFileStatus(error.message ?? String(error), true);
  } finally {
    editing = false;
    updateControls();
  }
}

function downloadSelected() {
  try {
    const bytes = module.FS.readFile(exportFile.value);
    const url = URL.createObjectURL(new Blob([bytes], { type: "application/octet-stream" }));
    const link = document.createElement("a");
    link.href = url;
    link.download = filename(exportFile.value);
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 30_000);
  } catch (error) {
    setFileStatus(`Download failed. ${error.message ?? error}`, true);
  }
}

function startGame() {
  if (!canStart()) return;
  if (state === "ready") {
    launch();
    return;
  }
  startRequested = true;
  byId("launcher").hidden = true;
  byId("files").hidden = true;
  byId("cancel").textContent = "Back to menu";
  setStatus(state, "Loading game files. The game starts when they are ready…");
}

function launch() {
  try {
    startRequested = false;
    const argv = launchArguments(scenario.value, player.value);
    setStatus("starting", "Starting the game…");
    byId("launcher").hidden = true;
    byId("files").hidden = false;
    byId("game").hidden = false;
    // A game that fails to load falls back to the engine's own menu. This is the way out.
    byId("end-game").disabled = false;
    updateControls();
    canvas.focus({ preventScroll: true });
    // Without a wait for game files, this is still the Start gesture that lets SDL open its AudioContext.
    const code = module.callMain(argv);
    if (typeof code === "number" && code !== 0) module.onOpenClonkExit(code);
  } catch (error) {
    if (error !== "unwind") {
      console.error(error);
      stopWithError(`Could not start OpenClonk. ${error.message ?? error}`);
    }
  } finally {
    resumeAudio();
  }
}

byId("launch-form").addEventListener("submit", (event) => {
  event.preventDefault();
  startGame();
});

byId("create-form").addEventListener("submit", (event) => {
  event.preventDefault();
  const input = byId("player-name");
  void addArchive(async () => {
    const profile = await createProfile(input.value);
    input.value = "";
    return { kind: "player", ...profile };
  });
});

importFile.addEventListener("change", () => {
  const file = importFile.files[0];
  importFile.value = "";
  if (file) void addArchive(() => readImport(file));
});
player.addEventListener("change", updateControls);
exportFile.addEventListener("change", updateControls);
byId("export").addEventListener("click", downloadSelected);
byId("sync").addEventListener("click", () => {
  refreshFiles();
  void flush();
});
byId("audio").addEventListener("click", () => {
  resumeAudio(true);
  canvas.focus({ preventScroll: true });
});
byId("fullscreen").addEventListener("click", () => {
  canvas.focus({ preventScroll: true });
  if (!canvas.requestFullscreen) {
    setStatus(state, "Fullscreen is unavailable in this browser.");
    return;
  }
  void canvas.requestFullscreen().catch((error) => setStatus(state, `Fullscreen failed. ${error.message}`));
});
byId("cancel").addEventListener("click", () => {
  if (startRequested) {
    setStatus(state, "Loading game files…");
    showMenu();
  } else {
    loading?.abort();
  }
});
byId("retry").addEventListener("click", () => {
  void (module ? loadGameFiles() : boot());
});
byId("save-game").addEventListener("click", async () => {
  if (state !== "running") return;
  const button = byId("save-game");
  button.disabled = true;
  try {
    if (!module._OpenClonkWebSave()) throw new Error("The engine could not save this game.");
    if (await flush()) setFileStatus("Quick save stored in this browser.");
    else setFileStatus("Quick save is available to download.");
  } catch (error) {
    setFileStatus(error.message ?? String(error), true);
  } finally {
    if (state === "running") button.disabled = false;
    canvas.focus({ preventScroll: true });
  }
});

function requestEnd() {
  if (state !== "running" && state !== "starting") return;
  byId("save-game").disabled = true;
  byId("end-game").disabled = true;
  module._OpenClonkWebQuit();
}

byId("end-game").addEventListener("click", requestEnd);
byId("reload").addEventListener("click", async () => {
  if (loading || editing) return;
  const button = byId("reload");
  button.disabled = true;
  updateControls();
  const persisted = await flush();
  if (!persisted && activeStorage && !confirm("Browser storage did not save. Export your files before ending this session. Continue?")) {
    button.disabled = false;
    updateControls();
    return;
  }
  flush = () => Promise.resolve(false);
  await activeStorage?.close();
  // SDL and OpenAL leave event handlers and a timer on the page, which keep the whole engine in memory.
  // Only a page reload removes them.
  try {
    sessionStorage.setItem(RETURN_KEY, JSON.stringify({ scenario: scenario.value, player: player.value }));
    location.reload();
  } catch {
    // Without session storage, drop the scenario link instead.
    location.replace(location.pathname);
  }
});
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState === "hidden") void flush();
});
window.addEventListener("pagehide", () => { void flush(); });
// SDL only checks the canvas size on window resizes, but fullscreen and layout changes affect it too.
const canvasSize = new ResizeObserver(() => {
  if (canvas.clientWidth && canvas.clientHeight) window.dispatchEvent(new UIEvent("resize"));
});

canvasSize.observe(canvas);
for (const event of ["pointerup", "keydown"])
  canvas.addEventListener(event, () => resumeAudio(), { capture: true });
canvas.addEventListener("webglcontextlost", (event) => {
  event.preventDefault();
  if (state === "running" || state === "starting") {
    graphicsContextLost = true;
    setStatus(state, graphicsLossMessage);
    requestEnd();
  }
});

void boot();
