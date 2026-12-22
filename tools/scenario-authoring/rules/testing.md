# Validate behavior and inspect results

[Routes](../AGENTS.md) · [Fast checks](validation.md) · [Callbacks](callbacks.md) · [Effects](effects.md)

## Choose the smallest meaningful tier

1. **Structural + syntax check**: `python3 tools/scenario-authoring/check.py path/MyScenario.ocs --syntax` (grammar only; does not link unknown symbols).
2. **Live iteration (`tools/oc_ctl.py`, default for authoring & debugging)**: keep one hidden (`--mode hidden`) or shared Qt editor (`--mode editor`) session open, edit `.ocs`/`.ocd` files on disk, hot-reload in-place, step frames, inspect state/UI, and capture screenshots without restarting.
3. **One-shot sweeps (`tools/oc_run.py`)**: isolated headless determinism/sync checks (`--frames`, `--quit-on-gameover`) or scripted batch `world:`/`screen:` captures.
4. **Reusable fixture suites (`run_tests.py`)**: frame-scheduled `SAAssert` / `SATestRun` scenarios for repeatable regression tests.

Never report a syntax or headless pass as visual/interactive verification.

Use `oc_ctl.py` or `oc_run.py` for screenshots as both set `ShowStartupMessages=0` to hide the player's initial control overlay.

## Building binaries

Configure once with `python3 tools/worktree_setup.py`, then build `ninja -C build openclonk openclonk-server c4script`.

## Live iteration loop (`tools/oc_ctl.py`)

```sh
python3 tools/oc_ctl.py start --replace --mode hidden --paused --seed 1 path/MyScenario.ocs  # or --mode editor
python3 tools/oc_ctl.py batch '[{"cmd":"step","frames":30},{"cmd":"context"},{"cmd":"world","path":"build/map.png"}]'
python3 tools/oc_ctl.py reload MyObj --kind def        # hot-reload one .ocd (live planet/ works on macOS too)
python3 tools/oc_ctl.py reload --kind scenario         # clean in-place reset to frame 0 after editing Map.c/Script.c
python3 tools/oc_ctl.py camera --obj 1431 --zoom 3.5 && python3 tools/oc_ctl.py screen build/closeup.png
python3 tools/oc_ctl.py gui && python3 tools/oc_ctl.py click --label "Shovel"  # C4GUI & in-game script menus; also: key --state down|up
python3 tools/oc_ctl.py stop
```

## One-shot runs (`tools/oc_run.py`)

```sh
python3 tools/oc_run.py --mode headless --unthrottled --seed 1 --frames 200 --quit-on-gameover path/MyScenario.ocs
python3 tools/oc_run.py --mode gui --unthrottled --seed 1 --actions "f120:world:map.png;f120:screen:hud.png;f125:quit" path/MyScenario.ocs
```

## Frame-scheduled behavior fixtures (`run_tests.py`)

Copy [Behavior.ocs](../examples/Behavior.ocs/) to a new unpacked `.ocs` and schedule `SAAssert` cases with `SATestRun` from `Initialize()` (see [AuthoringTests.c](../examples/Behavior.ocs/System.ocg/AuthoringTests.c)).

```sh
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs --output build/scenario-tests/bounce-headless
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs --mode capture --output build/scenario-tests/bounce-capture
```

- Pass `--capture-frame N` if a capture suite needs more than 60 frames, and `--context-root` for scenarios inside an `.ocf`.
- Native examples: [LiquidContainer](../../../planet/Tests.ocf/LiquidContainer.ocs/Script.c), [AI](../../../planet/Tests.ocf/AI.ocs/Script.c), [Issues assertion helpers](../../../planet/Issues.ocf/System.ocg/Testing.c).
