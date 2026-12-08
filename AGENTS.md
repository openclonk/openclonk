# Repository agent entry point

## Engine building, debugging, and verification

- **Fast worktree setup**: run `python3 tools/worktree_setup.py` to configure `build/` with Ninja + scoped `ccache` + `build/planet` symlink, then build with `ninja -C build openclonk openclonk-server c4script`.
- **Isolated runner (`tools/oc_run.py`)**: handles isolated `UserDataPath`, silent windowed config, auto-generated dummy `.ocp` player (no first-run popup), timeouts, and merged stdout/`OpenClonk.log` error checking:
  - **UI / menu / HUD screenshot & interaction** (works even when the desktop is locked or unfocused):
    ```sh
    python3 tools/oc_run.py --mode gui --startup options --size 1280x720 \
      --actions "r15:screen:options.png;r20:click:900,600;r25:screen:after.png;r30:quit"
    ```
  - **In-game world or viewport capture**:
    ```sh
    python3 tools/oc_run.py --mode gui --unthrottled --seed 1 \
      --actions "f120:world:map.png;f120:screen:hud.png;f125:quit" path/to/Scenario.ocs
    ```
  - **Headless deterministic simulation & sync check**:
    ```sh
    python3 tools/oc_run.py --mode headless --unthrottled --seed 42 --frames 400 \
      planet/Tests.ocf/ProfileSlice.ocs
    ```
- **Action syntax (`--debug-actions`)**: `r<N>` = render frame, `f<N>` = game frame; verbs: `screen:<path>`, `world:<path>`, `key:<Name>`, `click:<x>,<y>` (drawable pixels), `resize:<W>x<H>`, `script:<C4Script>` (escape internal semicolons as `\;`), `quit`.
- **3D mesh roundtrip (`tools/mesh/`)**: edit or create `.ocd` 3D models in modern Blender (4.5/5.0+) without needing `openclonk-resources` or legacy Ogre plugins:
  - Unpack an existing `.ocd` mesh + skeleton into `.blend`:
    ```sh
    /Applications/Blender.app/Contents/MacOS/Blender --background --factory-startup \
      --python tools/mesh/ogre_to_blend.py -- --ocd planet/Objects.ocd/Structures.ocd/Windmill.ocd --out /tmp/windmill.blend
    ```
  - Export edited `.blend` back to `Graphics.mesh` + `.skeleton` (via glTF 2.0, preserving `Scene.material` and action names):
    ```sh
    python3 tools/mesh/export_asset.py /tmp/windmill.blend \
      --out-dir planet/Objects.ocd/Structures.ocd/Windmill.ocd --skeleton-name Windmill.skeleton
    ```
- **CI regression suites**: `python3 tools/ci_scenarios.py build`, `python3 tools/ci_savegame.py build`, `python3 tools/ci_replay.py build`, `python3 tools/ci_network.py build`, and `ctest --test-dir build --output-on-failure`.

## Native scenario authoring

For OpenClonk scenarios, maps, materials, scripts, custom objects, dialogue, audio,
and gameplay tests, start at [native scenario authoring](tools/scenario-authoring/AGENTS.md).
It routes each task to short, focused rules. Read only the relevant linked files.

Cursor loads [.cursor/rules/scenario-authoring.mdc](.cursor/rules/scenario-authoring.mdc)
on every turn. Before creating or editing a scenario or custom object, follow that
rule and read the router plus the task's linked rule files.

For maintaining those rules as you learn, read [rule maintenance](tools/scenario-authoring/rules/maintenance.md).
