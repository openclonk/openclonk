# Build, SDL, audio and controls

## Build graph and guards

Select the toolchain with `CMAKE_SYSTEM_NAME STREQUAL "Emscripten"`. Introduce a derived feature macro such as `OC_PLATFORM_WEB` in `config.h.cmake` for application and platform source selection. Use `__EMSCRIPTEN__` for Emscripten header and API boundaries. Put the browser compile and link options on an INTERFACE target consumed by all relevant engine libraries and the final executable. Keep `USE_SDL_MAINLOOP` as a capability of desktop SDL and Web. Browser branches must avoid broadening `USE_CONSOLE`, `WIN32`, `UNIX` or `HEADLESS_ONLY`.

Use two clean build roots and one source checkout. The host build compiles `c4group` and `oc-licenses-into-code` and exports `NativeToolsExport.cmake`. The current cross-configure already expects `IMPORT_NATIVE_TOOLS` and refers to `native-c4group` and `native-oc-licenses-into-code`. Validate that imported tools exist and execute on the build host. Use them for packaging and generated sources. Run both builds at the same revision.

Illustrative commands after the CMake work lands.

```sh
cmake -S . -B out/host -G Ninja -DC4GROUP_TOOL_ONLY=ON
cmake --build out/host --target c4group oc-licenses-into-code
emcmake cmake -S . -B out/web -G Ninja \
  -DIMPORT_NATIVE_TOOLS=/absolute/path/out/host/NativeToolsExport.cmake \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build out/web --target openclonk web-assets
```

Build the game and packaged assets in the Web graph. Gate server, netpuncher, GTK mape, Qt editor, launch/update helpers, desktop installer, GTK/GLib, X11/GLX, Readline, Backward, DbgHelp, UPnP, host /proc discovery and desktop rt linkage out of the graph. Emscripten satisfies CMake's UNIX check, so audit each such branch. Preserve native tool, server and legacy cross support. Use scalar Blake2 and test CMake try-compile, C++ exceptions, wasm32 widths, POSIX file calls, TinyXML and getopt. Keep C++14, first validate exception catching and make the initial graph single-threaded. Audit the particle and screenshot worker paths before selecting synchronous implementations. Keep Wasm SIMD, pthreads, Asyncify and cross-origin isolation optional. If a required worker cannot be made cooperative at acceptable cost, measure a separately configured pthread build under COOP/COEP.

Fix host tool lookup for Zlib in a nonstandard prefix before relying on the tool-only bootstrap. Track individual asset and license inputs in the Web target and rebuild on nested edits. Native c4group can report a failed pack while returning zero, so validate its output and required entries before publishing. Keep native-only CLI tests on the host, including the CMake c4script invocation that currently bypasses the cross emulator. Build C++ unit and native script tests as part of the host baseline.

Pin emsdk and out-of-tree target dependencies by exact version and checksum once the spike verifies them. Inspect the pinned SDK's port list and record `emcc -v`, literal resolved link flags, expected output files, and dependency licenses. Reject accidental host headers and libraries. Scope skip checks and SDK flags to the Web target. [Emscripten build integration](https://emscripten.org/docs/compiling/Building-Projects.html) · [SDK ports](https://github.com/emscripten-core/emscripten/tree/main/tools/ports)

## Dependencies

- **SDL2.** Start with the pinned emsdk SDL2 port. Reuse event translation, controller mappings and window interfaces. Avoid an SDL3 migration in the same change.
- **GPU.** Use GLES3 headers and request WebGL 2 explicitly. Skip Epoxy and host OpenGL discovery for Web. Keep desktop context and loader paths available.
- **Content codecs.** Start with Emscripten ports for zlib, libpng, libjpeg and FreeType plus vendored TinyXML. Confirm exact port names and options on the chosen SDK with `emcc --show-ports`. Test a compressed C4Group, PNG, JPEG and a rendered TrueType glyph. If a port is missing, cross-build the pinned upstream tarball against the target sysroot.
- **Audio.** Bring up rendering with `Audio_TK=none`, then try the Emscripten SDL2_mixer port with Ogg enabled. Audit `C4MusicSystem.cpp` for failed device open and fade/cleanup, `C4MusicFile.cpp` for music lifecycle and stale mixer branches, and `C4SoundLoaders.cpp` for validated memory-file sizes and ownership. Keep Emscripten OpenAL as an alternate if mixer parity fails. OpenAL needs a target Vorbis decoder and FreeALUT or a small WAV loader. Its EFX path needs separate feature checks. Prove WAV effects, Ogg music, positional mixing and lifecycle on the pinned SDK. Direct Web Audio is a fallback if neither backend passes. [Emscripten SDL2_mixer port](https://github.com/emscripten-core/emscripten/blob/main/tools/ports/sdl2_mixer.py) · [Emscripten audio support](https://emscripten.org/docs/porting/Audio.html) · [Web Audio](https://www.w3.org/TR/webaudio-1.1/)
- **HTTP and transport.** Adapt Fetch and WSS to the engine's asynchronous interfaces. Keep libcurl and native sockets on desktop. See [browser services](browser-services.md).

## SDL runtime baseline and browser lifecycle

The SDL desktop path currently requests GL 3.2 core in `C4WindowSDL.cpp` and falls back to 3.1 in `C4DrawGLCtx.cpp`. Verify the current build in native Linux under X11 and Wayland with SDL2 before changing it. Compile both game and server in the SDL2 configuration. Capture boot, menu and scenario, fullscreen/windowed resize, DPI, key/mouse/gamepad, audio and clean shutdown. Treat fixes confirmed on native SDL separately from browser-only replacements. The earlier Windows run exercised Win32, so it supplies no SDL main-loop evidence.

Reproduce and fix the following source-audit findings in the native SDL lane.

- `C4AppSDL::HandleSDLEvent` can dereference an absent controller handler or a stale SDL window. The SDL+Qt editor's gamepad pump can consume unrelated events. Give the event queue one owner and add null/stale-window and disabled-controller tests.
- In `C4GamePadCon.cpp`, controller-added events carry device indices while the opener walks controller ordinals. Removal and axis events use instance IDs. Open the exact event index, keep the full instance ID, handle failed opens and unavailable haptics, and make reversal and disconnect release all per-device state. Test two controllers and a preceding unsupported joystick.
- SDL app video modes cache a single enumeration count and use unchecked mode lookups. SDL resize supplies logical sizes while `GetSize` reports drawable pixels. Test resize and display switching natively, and use single-source canvas/drawable mapping in Web. Correct flipped or horizontal-only wheel behavior and verify that SDL scancode strings round-trip to the same engine key codes.
- `EnumerateMultiSamplesSDL` queries GL state before the first current context and uses hidden-window creation as a sample-support proxy. For Web, start without that probe and ask the active context for supported samples. Audit native behavior independently.

`ClonkMain.cpp` calls `Application.Run()` and has native process/relaunch behavior. Reuse SDL translation in `C4AppSDL.cpp` and `C4WindowSDL.cpp` where proven. Give Web an explicit start, per-frame pump and asynchronous shutdown. Poll SDL events, drain browser completions, advance fixed engine ticks with bounded catch-up, and render. Start with a direct scenario smoke while auditing nested `ScheduleProcs()` waits in `C4GuiDialogs` and the network lobby. Browser menu, modal flows, loading and network waits must yield. Use `emscripten_set_main_loop_arg` or an equivalent RAF integration. Define how backgrounding pauses single-player and how multiplayer resynchronizes or disconnects. Test exit and scenario restart without a page reload. [Emscripten runtime](https://emscripten.org/docs/porting/emscripten-runtime-environment.html)

The browser branch owns canvas CSS size, pixel-scaled drawable size, user-gesture fullscreen, async clipboard where needed and focus, context, and visibility events. Desktop display enumeration, video-mode switches and X11 hints stay desktop-only. Reconcile event and render coordinates under DPR and browser zoom. Test keyboard remapping, text/IME, aim, buttons, wheel, Escape, losing focus with buttons held, resize and context restore. Validate controller connect, mapping, dead zones and disconnect on real browsers and avoid duplicate SDL/DOM events. Check keyboard/mouse requirements on mobile before offering touch controls. [SDL2 GL attributes](https://wiki.libsdl.org/SDL2/SDL_GLattr) · [SDL2 controllers](https://wiki.libsdl.org/SDL2/SDL_GameControllerOpen)

Use the Start action to unlock or resume audio, remain playable if permission is denied, and exercise WAV, Ogg, music, panning, volume, loops, shutdown and resume. Test real content, including the SlimeWorld boing and splash, with actual browser audio evidence.
