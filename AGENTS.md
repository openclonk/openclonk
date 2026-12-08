# Repository agent entry point

## Engine building, debugging, and verification

- **Fast worktree setup**: run `python3 tools/worktree_setup.py` to configure `build/` with Ninja + scoped `ccache` + `build/planet` symlink, then build with `ninja -C build openclonk openclonk-server c4script`.
- **Isolated runner (`tools/oc_run.py`)**: handles isolated `UserDataPath`, silent windowed config, auto-generated dummy `.ocp` player (no first-run popup), timeouts, and merged stdout/`OpenClonk.log` error checking:
  - **UI / menu / HUD screenshot & interaction** (runs in a hidden 1× background window by default so it never disturbs desktop work; pass `--visible` to show a window):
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
- **Action syntax (`--debug-actions`)**: `r<N>` = render frame, `f<N>` = game frame; verbs: `screen:<path>`, `world:<path>`, `key:<Name>`, `click:<x>,<y>` (drawable pixels), `resize:<W>x<H>`, `script:<C4Script>`, `quit`. Add `--quit-on-gameover` to exit cleanly as soon as a scenario reaches `GameOver()`.
- **Persistent live session (`tools/oc_ctl.py` / `--control-socket`, preferred for UI/gameplay debugging & hot-reload)**: run an interactive engine session (`--mode hidden` for autonomous background work, `--mode editor` or `--mode visible` for shared live editing). Chain related calls (`&&` or `batch`) in one shell command to avoid extra round-trips:
  ```sh
  python3 tools/oc_ctl.py start --mode hidden --paused path/to/Scenario.ocs  # or --mode editor / --startup options
  python3 tools/oc_ctl.py batch '[{"cmd":"context"},{"cmd":"defs","filter":"wind"},{"cmd":"materials","solid_only":true}]'
  python3 tools/oc_ctl.py eval "FrameCounter()" && python3 tools/oc_ctl.py step 20 && python3 tools/oc_ctl.py reload Clonk --kind def  # or --kind file|scenario
  python3 tools/oc_ctl.py gui && python3 tools/oc_ctl.py click --label "Graphics"  # works for C4GUI dialogs & in-game menus; also: type, key --state down|up, camera
  python3 tools/oc_ctl.py screen shot.png && python3 tools/oc_ctl.py stop
  ```
- **CI regression suites**: `python3 tools/ci_scenarios.py build`, `python3 tools/ci_savegame.py build`, `python3 tools/ci_replay.py build`, `python3 tools/ci_network.py build`, and `ctest --test-dir build --output-on-failure`.

## Native scenario authoring

For OpenClonk scenarios (`.ocs`), maps, materials, C4Script, and custom objects (`.ocd`), start at [tools/scenario-authoring/AGENTS.md](tools/scenario-authoring/AGENTS.md) and read only the task routes you need.
