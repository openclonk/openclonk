# OpenClonk Emscripten port plan

This plan uses the SvenTwo OpenClonk 9.0-alpha checkout at `f8419789d` with local engine and SlimeWorld changes. The [implementation log](PROGRESS.md) records completed gates, test evidence, and remaining work. See the [browser build instructions](../../tools/web/README.md) to rebuild and launch the current single-player port.

## Ship target

Ship the existing fullscreen game as a browser client. A player can open a static HTTPS page, start a built-in scenario, use keyboard and mouse, hear game audio, and save or import a player and a game. The first multiplayer delivery adds private rooms via a browser-compatible transport and verifies compatibility with a matching native build. Editing, native LAN discovery, automatic updates, public league access, and legacy Internet join paths are outside this delivery.

Use an Emscripten wasm32 build, single-threaded game execution, SDL2 input and canvas support, WebGL 2, asynchronous HTTPS asset loading, and IndexedDB-backed user files. Choose the audio backend through the dependency spike. Use an explicit binary WSS transport for multiplayer. Keep WebGPU behind a decision gate backed by measurements.

- [Build, SDL, audio and controls](build-and-platform.md)
- [Landscape, 2D, meshes and WebGPU decision](graphics.md)
- [Assets, persistence and multiplayer](browser-services.md)

## Delivery sequence and exit gates

1. **Baseline and toolchain.** Record the checkout revision and toolchain lock. Build native Linux SDL2 on X11 and Wayland, and rerun the Windows and Cocoa smoke baselines. Log SDL, GL vendor and limits, input and shutdown events. Fix verified SDL failures independently. Build and run native asset tools, then compile and link a minimal Wasm SDL2 program with audited Web dependencies. Exit when clean builds use target libraries only and host tools never execute Wasm.
2. **Web shell and rendering spike.** Start the engine with a cooperative browser loop, render the menu and UI, draw a representative landscape with and without fog of war, and draw an animated mesh. Capture GPU limits, shader logs, screenshots and memory. Decide WebGL 2 texture packing here. Escalate to a WebGPU prototype only if its documented gate is met. Exit when desktop and browser can render the same fixtures and the browser loop yields, survives resize and reports a useful error if WebGL 2 is unavailable. A separate large-map gate uses City Life's full-size landscape.
3. **Playable single-player.** Deliver HTTPS manifests and packages, player creation, save/resume, audio unlock, keyboard/mouse and browser lifecycle behavior. Play Tutorial01 and SlimeWorld far enough to verify spawn, movement, shovel, bounce and impact, terrain edits, sound, animation, save and reload. Cover slow loads, context loss, scale and denied storage. Ship gamepad after device checks. Touch needs a separate playable controls milestone if it is offered.
4. **Multiplayer.** Deliver opt-in private rooms over WSS, test two browser clients and desktop/browser on the same revision. Reuse existing session and recording semantics where verified. Confirm ordering, initial resource transfer, reconnect or graceful disconnect, and deterministic sync at fixed checkpoints. Keep browser multiplayer unavailable in builds whose transport or determinism gates fail.
5. **Harden and publish.** Run the browser matrix and physical-device spot checks. Host build resources, assets and the room service over HTTPS/WSS and test the deployment configuration. Publish a distributable build, dependency and asset notices, reproducible build instructions and known capability limits.

## Required evidence

- **Build isolation.** Clean native Windows, Linux SDL2 and macOS Cocoa builds, plus a Linux headless and host-tool build and the pinned browser build. Verify target link maps, generated headers and that optional desktop integrations are excluded only from Web. Test release and assertions-enabled Web builds on CI.
- **Browsers.** Test current Chromium and Firefox, plus Playwright WebKit in CI and real Safari on supported macOS and iOS where Web play is offered. Test a real discrete GPU and an integrated GPU. Software WebGL is useful for CI screenshots. Use physical GPUs for capability and performance acceptance.
- **Launch and play.** Capture startup stage events, browser console and Wasm errors, shader logs, GPU limits, asset timings and game checkpoints. Fail on crashes, missing resources, layout clipping at supported resolutions or persistent GL errors. Exercise scenario re-entry in the same process and asynchronous work finishing after a scenario switch.
- **Graphics.** Retain screenshot references and tolerances per fixture. Record median and p95 frame time, memory high-water mark, texture dimensions and upload cost. Set a provisional playability floor of 30 fps at 1280×720 on a selected integrated GPU and verify stable simulation timing under slow frames. Publish hardware and browser versions with measurements.
- **Storage and downloads.** Test new and persisted profiles, native import and export compatibility, reload, restart, upgrade, denied storage and quota, multiple tabs, failed HTTPS/CORS requests and interrupted updates. Verify filename resolution and that the engine never starts on a mix of game and package versions.
- **Networking.** Exercise lobby, ready/start, initial resources, controls, chat, sustained play and reconnect under latency, bandwidth limits, jitter and forced interruption. Compare replay and state fingerprints at fixed ticks. Verify relay authentication, message size and rate limits, and room isolation.

## Work packages

Build and SDL, rendering, browser storage/downloads and transport can progress as separate work packages. The browser shell owns the asynchronous startup state machine. Rendering and SDL agree on canvas ownership and context recovery before merging. Multiplayer begins after browser gameplay and native/Wasm replay parity. Keep independent native bug fixes in separate patches.
