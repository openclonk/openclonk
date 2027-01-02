# OpenClonk browser shell

## Build and stage

Use Emscripten SDK 7.0.3 (with the built-in SDL 3, OpenAL, Ogg, and Vorbis ports), Ninja, CMake 3.16 or later, Python 3.9 or later, and a native C++ toolchain with zlib for the host tools. Activate Emscripten in the shell running `emcmake`.

```powershell
cmake -S . -B out/host -G Ninja -DC4GROUP_TOOL_ONLY=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build out/host --target c4group oc-licenses-into-code
$hostExport = (Resolve-Path out/host/NativeToolsExport.cmake).Path
emcmake cmake -S . -B out/wasm -G Ninja "-DIMPORT_NATIVE_TOOLS=$hostExport" -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build out/wasm --target web-assets
```

The final command builds `openclonk.mjs` and `openclonk.wasm` and stages the launcher and game packs under `out/wasm/web`. It uses native asset tools from the same checkout. CMake selects the browser paths when its target system is Emscripten. Configure with `-DOC_WEB_INCLUDE_MUSIC=OFF` to omit the optional music pack, or `-DAudio_TK=none` for a silent engine. `-DCMAKE_BUILD_TYPE=Debug` enables Emscripten assertions.

The packer checks the produced C4Group streams and case-exact required entries with the native tools and Python, then hashes the archive bytes. It publishes `asset-manifest.json` after staging the packs and shell. Each pack gets the URL `assets/<buildId>/<path>`. The manifest carries `version: 1`, `buildId`, and `entries` with `path`, `size`, `sha256`, and `required`. The build ID hashes an index of the entries sorted by path.

For a local run, serve the staged directory and open `http://127.0.0.1:8000/`. Loopback qualifies as a browser secure context. Choose a tutorial or Sandbox, create or import a player, and press Start. You can import a packed scenario or saved game through the launcher.

Add `?scenario=Tutorial01` or `?scenario=Sandbox` to open a fresh game directly. Use the bundled scenario filename with or without `.ocs`. The launcher uses the first available player profile or creates `Player` if none exists. If the browser holds audio until a user gesture, click **Enable sound** or the game canvas.

Use `?scenario=Sandbox&player=test` to start with a fresh **Test Player** every time. The session runs in memory without reading or changing saved profiles, settings or games. Download anything you want to keep before reloading. The player option only applies to valid bundled scenario links.

For scenarios that define parameters, append `&scenpar=Difficulty=2` to a direct link. Repeat `scenpar=ID=value` for additional settings. Use the exact parameter ID and numeric value from the scenario's `ParameterDefs.txt`. The launcher accepts up to 32 signed 32-bit integer settings and ignores malformed entries. Returning to the menu clears the link settings.

```powershell
python -m http.server 8000 --bind 127.0.0.1 --directory out/wasm/web
```

Deploy the shell, runtime, and manifest together under a versioned HTTPS release URL. Serve pack URLs as immutable, the manifest with revalidation, `.mjs` as JavaScript, and `.wasm` as `application/wasm`. WebGL 2 is required. The game and editor remain separate, and the browser launcher currently offers single-player.

## Sync to tonky.cc

Run the deployment command from the OpenClonk checkout. It builds the configured Web target and repacks the current scenario sources, then stages the files under `/var/www/tonky.cc/openclonk/releases/`. It checks the versioned HTTPS files and MIME types before atomically switching the public launcher. Nginx serves the static files through its existing site on port 443, so this sync requires no service restart. The launcher is available at `https://tonky.cc/openclonk/` after activation and accepts links such as `?scenario=Tutorial01`.

```powershell
.\tools\web\sync-tonky.ps1
```

The PowerShell wrapper uses `awsIrcBouncer.pem` beside the OpenClonk checkout or the path in `SYNC_PEM`. Use `-Identity` to override it. The wrapper makes an owner-only temporary copy for Windows OpenSSH and deletes that copy on exit. On other platforms run `python tools/web/deploy_tonky.py --identity /path/to/key.pem`, or use an already configured SSH identity. The host key must already be trusted by OpenSSH, and the server account needs permission to run the publisher via `sudo -n`. The key stays local.

The default Windows build directory is `%LOCALAPPDATA%\OpenClonkBuild\wasm-4.0.23`. The PowerShell wrapper accepts `-BuildDir` for a different configured build and `-SkipBuild` to publish an existing distribution. The Python CLI accepts `--build-dir`, `--skip-build`, and `--prepare-only path/to/release.tgz` for local packaging. Update the scenario files under the groups built by `web-assets` before syncing. To add another launcher entry, register the scenario in `profiles.mjs`. The deployment contains the current engine and game groups. Player files and saved games remain in browser storage unless the player exports them.

The stable launcher checks the current release hash over HTTPS with browser caching bypassed before starting the game. If the launcher was cached, it fetches the new entry point while keeping the scenario URL. The shell still verifies pack hashes and can reuse versioned HTTP downloads. On tonky.cc, install `nginx-launcher-cache.conf` under `/etc/nginx/conf.d/` at HTTP scope and run `nginx -t` before reloading Nginx. This one-time configuration makes the two stable launcher URLs non-cacheable. Routine release updates still use the static publisher.

## Engine and browser contract

The shell imports the default Emscripten factory from `./openclonk.mjs` with `noInitialRun: true`, `canvas`, and `locateFile`. The engine needs the modularized ES module build, the legacy filesystem with IDBFS linked, and the runtime exports `FS,IDBFS,callMain`.

The shell first loads the engine, creates `/oc/tmp`, and populates `/oc/user` from IDBFS, which makes the menu usable. Behind the menu it loads all packs in parallel, verifies them and writes them to `/oc/assets`. Verified packs stay in the browser's Cache Storage by content hash, so later visits only download packs that changed. If Start is pressed before the packs are complete, the shell shows the progress and launches the game afterwards. The engine uses those paths for game data, scratch files, and writable user data. To launch, the shell synchronously calls `callMain(["--nonetwork", scenarioPath, playerPath])` with absolute paths and resumes the OpenAL audio context when available. The canvas also retries audio on later gestures. The launcher offers the built-in tutorials and Sandbox, plus imported or locally generated packed saves.

Only one tab holds the writable IDBFS mount. A tab that cannot mount and populate it plays with temporary storage and can download its files. The launcher creates native packed profiles, validates packed `.ocp` and `.ocs` imports, and adds a numeric suffix on filename collisions. Profiles live directly under `/oc/user` and saves under `/oc/user/Savegames.ocf`. Files export as their original packed bytes.

The engine calls the following functions on its Module object. The shell emits the resulting events on `window`.

- `onOpenClonkReady()` emits `openclonk:ready` with empty detail.
- `onOpenClonkExit(status)` emits `openclonk:exit` with `{ status }`.
- `onOpenClonkFilesChanged()` emits `openclonk:files-changed` with empty detail.
- `onOpenClonkLog(text)` emits `openclonk:log` with `{ text }`.

The **Quick save** button calls the engine's quick-save path and updates `Browser.ocs`. The file-change hook queues an IDBFS flush. Wait for `#storage-status[data-state="saved"]` to observe a successful flush. The launcher also flushes on engine exit and attempts to flush when the page goes into the background. **End game** and **Return to launcher** let you select the save and start a fresh engine session in the same tab. Export important saves using the Files panel, especially if storage is temporary.

## Test entry points

From `tools/web`, run the pure checks with Node 22+ and Python 3.12.

```powershell
node --test shell.test.mjs
python -B -m unittest -v test_pack_assets
```

Browser tests can wait for `#status[data-state="ready"]` before choosing `#scenario` and `#player`, creating a player with `#player-name` and `#create`, or choosing a file with `#import-file`. While packs are loading the state is `downloading`, and the menu can already be used. Activating `#start` moves the shell to `starting`, after the download if necessary. The first engine frame moves it to `running` and fires `openclonk:ready`. The engine renders into `#canvas`; terminal shell states are `exited`, `error`, and `cancelled`. The active asset release is available on `#status[data-build-id]`.

For export, select the profile or save in `#export-file` and click `#export`. Use `#sync` for a manual browser flush. Check `#storage-status[data-state]` for `available`, `temporary`, `saving`, `saved`, or `error`. Use `#progress`, `#cancel`, and `#retry` for load and retry checks.

With Playwright installed and Chrome, Firefox, or WebKit available, run the integration smoke from the repository root.

```powershell
node tools/web-tests/playwright-smoke.mjs out/wasm/web chrome out/evidence/chrome
```

The runner starts an ephemeral loopback HTTP server. Set `OC_TEST_TLS_KEY` and `OC_TEST_TLS_CERT` to use HTTPS with a test certificate. Set `OC_SMOKE_SCENARIO=Tutorial01.ocs` to select a bundled scenario, or use `OC_SMOKE_SCENARIO_ARCHIVE` with a native packed `.ocs` to exercise the import flow. `OC_TEST_LANDSCAPE_SIZE` asserts the logged dimensions. Set `OC_TEST_STORAGE_ERRORS=1` with the optional music pack present to cover denied storage, two tabs, and a failed music download. `OC_TEST_NO_WEBGL=1` checks startup when WebGL 2 is unavailable. `OC_TEST_ENGINE_CAPTURE=1` exercises the engine's PNG export. `OC_TEST_SCENARIO_LINKS=1` covers direct links with new and existing profiles. Set `OC_TEST_WRAPPED_LIGHTING=1` to check light texture coordinates across planet seams in both directions and at wide zoom. `OC_PLAYWRIGHT_PACKAGE` accepts an absolute local package path when Playwright is installed outside the checkout.

Use `tools/web-tests/verify.mjs` for forced context loss and a browser PCM capture of SDL2_mixer. Pass the test name (`gpu` or `audio`), browser, distribution path, Playwright package path, and evidence directory. With Chrome, set `OC_REAL_GPU=1` to use its default graphics backend and `OC_TEST_FRAME_SAMPLE=1` to sample intervals between browser frames with WebGL draw calls.

```powershell
node tools/web-tests/verify.mjs gpu chrome out/wasm/web ./node_modules/playwright out/evidence/gpu
```
