# Repository agent entry point

## Engine building, debugging, and verification

- **Fast worktree setup**: run `python3 tools/worktree_setup.py` to configure `build/` with Ninja + scoped `ccache` + `build/planet` symlink, then build with `ninja -C build openclonk openclonk-server c4script`.
- **Live session controller (`tools/oc_ctl.py` / `--control-socket`, default for UI, gameplay, hot-reload & live editing)**: runs in a hidden 1× background window (`--mode hidden`, never disturbs desktop work) or shared Qt editor (`--mode editor` / `--mode visible`). Chain calls (`&&` or `batch`) in one shell command to avoid extra round-trips:
  ```sh
  python3 tools/oc_ctl.py start --replace --mode hidden --paused path/to/Scenario.ocs  # or --mode editor / --startup options
  python3 tools/oc_ctl.py batch '[{"cmd":"context"},{"cmd":"defs","filter":"wind"},{"cmd":"materials","solid_only":true}]'
  python3 tools/oc_ctl.py eval "FrameCounter()" && python3 tools/oc_ctl.py step 20  # multi-statement eval needs explicit 'return'
  python3 tools/oc_ctl.py reload Clonk --kind def  # or --kind file|scenario (live planet/ reload works on macOS too)
  python3 tools/oc_ctl.py gui && python3 tools/oc_ctl.py click --label "Graphics"  # C4GUI dialogs & in-game script menus; also: type, key --state down|up, camera
  python3 tools/oc_ctl.py screen shot.png && python3 tools/oc_ctl.py stop
  ```
- **One-shot runner (`tools/oc_run.py`, for headless sync checks & scripted batch captures)**: handles isolated `UserDataPath`, dummy `.ocp` player, timeouts, and merged stdout/`OpenClonk.log` error checking (`--actions` uses `r<N>` render / `f<N>` game frames with `screen:`, `world:`, `key:`, `click:`, `resize:`, `script:`, `quit`; add `--quit-on-gameover` to exit cleanly on `GameOver()`):
  ```sh
  python3 tools/oc_run.py --mode headless --unthrottled --seed 42 --frames 400 planet/Tests.ocf/ProfileSlice.ocs
  python3 tools/oc_run.py --mode gui --unthrottled --seed 1 --actions "f120:world:map.png;f120:screen:hud.png;f125:quit" path/to/Scenario.ocs
  ```
- **3D mesh roundtrip (`tools/mesh/`)**: unpack `.ocd` Ogre `.mesh`/`.skeleton` to `.blend` and export back via glTF 2.0 (preserving `Scene.material`, normals, and linear action keyframes) using Blender 4.5+:
  ```sh
  /Applications/Blender.app/Contents/MacOS/Blender --background --factory-startup --python tools/mesh/ogre_to_blend.py -- --ocd planet/Objects.ocd/Structures.ocd/Windmill.ocd --out /tmp/windmill.blend
  python3 tools/mesh/export_asset.py /tmp/windmill.blend --out-dir planet/Objects.ocd/Structures.ocd/Windmill.ocd --skeleton-name Windmill.skeleton
  python3 tools/mesh/bake_and_export.py /tmp/cabin.blend --out-dir planet/Objects.ocd/Structures.ocd/WoodenCabin.ocd --collection 01_Remodel_Work --skeleton-name WoodenCabin.skeleton  # multi-object Diffuse+AO bake -> export_asset.py
  ```
- **CI regression suites**: `python3 tools/ci_scenarios.py build`, `python3 tools/ci_savegame.py build`, `python3 tools/ci_replay.py build`, `python3 tools/ci_network.py build`, `python3 tools/ci_join.py build`, and `ctest --test-dir build --output-on-failure`.

## Creative content

Before adding, replacing or removing game art, music, sound or non-trivial text, read the [AI content rules](tools/ai-content.md).

## Native scenario authoring

For OpenClonk scenarios (`.ocs`), maps, materials, C4Script, and custom objects (`.ocd`), start at [tools/scenario-authoring/AGENTS.md](tools/scenario-authoring/AGENTS.md) and read only the task routes you need.
