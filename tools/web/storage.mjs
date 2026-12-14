import { SAVE_ROOT, TMP_ROOT, USER_ROOT } from "./profiles.mjs";

function syncFilesystem(fs, populate) {
  return new Promise((resolve, reject) => {
    fs.syncfs(populate, (error) => error ? reject(error) : resolve());
  });
}

async function claimUserMount(locks) {
  if (!locks) throw new Error("This browser cannot coordinate storage across tabs.");
  let release;
  const held = new Promise((resolve) => { release = resolve; });
  return new Promise((resolve, reject) => {
    locks.request("openclonk-web-user-v1", { ifAvailable: true }, (lock) => {
      if (!lock) {
        reject(new Error("Another tab is using OpenClonk browser storage."));
        return;
      }
      resolve(release);
      return held;
    }).catch(reject);
  });
}

export async function prepareStorage(module, locks, { temporary = false } = {}) {
  const fs = module.FS;
  fs.mkdirTree(USER_ROOT);
  fs.mkdirTree(TMP_ROOT);
  if (temporary) {
    // Keep the entire test session in memory, including crew, settings and saves.
    fs.mkdirTree(SAVE_ROOT);
    return { temporaryReason: "This link starts a fresh test player.", sync: null, close() {} };
  }
  const backend = module.IDBFS ?? fs.filesystems?.IDBFS;
  let release;
  let mounted = false;
  let temporaryReason;
  try {
    if (!backend) throw new Error("The engine build has no IDBFS backend.");
    release = await claimUserMount(locks);
    fs.mount(backend, {}, USER_ROOT);
    mounted = true;
    await syncFilesystem(fs, true);
  } catch (error) {
    if (mounted) fs.unmount(USER_ROOT);
    release?.();
    mounted = false;
    temporaryReason = error.message ?? String(error);
  }
  fs.mkdirTree(SAVE_ROOT);
  return {
    temporaryReason,
    sync: mounted ? () => syncFilesystem(fs, false) : null,
    close() {
      if (!mounted) return;
      fs.unmount(USER_ROOT);
      release();
      mounted = false;
    },
  };
}

// Requests during a write get a follow-up pass, with only one syncfs in flight.
export function createFlushQueue(sync, report = () => {}) {
  let pending = false;
  let active = null;
  async function drain() {
    while (pending) {
      pending = false;
      report("saving");
      try {
        await sync();
      } catch (error) {
        report("error", error);
        if (!pending) {
          active = null;
          return false;
        }
      }
    }
    active = null;
    report("saved");
    return true;
  }
  return () => {
    if (!sync) return Promise.resolve(false);
    pending = true;
    if (!active) {
      active = Promise.resolve().then(drain);
    }
    return active;
  };
}
