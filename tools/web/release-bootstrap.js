// Inlined in the stable launcher. Versioned game files can stay cached.
const releaseParameter = "__oc_release";
const embeddedRelease = document.querySelector("base[data-openclonk-release]").dataset.openclonkRelease;
const launcherURL = new URL(location.href);

async function currentRelease() {
  const indexURL = new URL("index.html", launcherURL);
  const response = await fetch(indexURL, {
    cache: "no-store",
    redirect: "error",
    signal: AbortSignal.timeout(5000),
  });
  if (!response.ok) throw new Error(`Launcher check returned HTTP ${response.status}`);
  const page = new DOMParser().parseFromString(await response.text(), "text/html");
  const release = page.querySelector("base[data-openclonk-release]")?.dataset.openclonkRelease;
  if (!release || !/^[a-f0-9]{64}$/.test(release)) throw new Error("Invalid launcher release");
  return release;
}

async function bootCurrentRelease() {
  let release;
  try {
    release = await currentRelease();
  } catch (error) {
    console.warn("Could not check for an OpenClonk update", error);
    release = embeddedRelease;
  }
  if (release !== embeddedRelease) {
    if (launcherURL.searchParams.get(releaseParameter) === release) {
      document.querySelector("#status").textContent = "The new OpenClonk release could not be loaded. Retry to check again.";
      const retry = document.querySelector("#retry");
      retry.hidden = false;
      retry.addEventListener("click", () => location.reload(), { once: true });
      return;
    }
    launcherURL.searchParams.set(releaseParameter, release);
    location.replace(launcherURL.href);
    return;
  }

  if (launcherURL.searchParams.has(releaseParameter)) {
    launcherURL.searchParams.delete(releaseParameter);
    history.replaceState(history.state, "", launcherURL.href);
  }
  await import(new URL("shell.js", document.baseURI).href);
}

window.addEventListener("pageshow", (event) => {
  const state = document.querySelector("#status").dataset.state;
  if (event.persisted && state !== "running" && state !== "starting") location.reload();
});

void bootCurrentRelease();
