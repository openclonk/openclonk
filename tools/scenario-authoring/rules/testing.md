# Validate behavior and inspect results

[Routes](../AGENTS.md) · [Fast checks](validation.md) · [Callbacks](callbacks.md) · [Effects](effects.md)

## Choose the smallest meaningful tier

1. **Structural + syntax check**: `python3 tools/scenario-authoring/check.py path/MyScenario.ocs --syntax` (no game execution; grammar only, does not link unknown symbols).
2. **Headless simulation / assertions**: real engine linking, landscape/object creation, callbacks, and frame assertions via `tools/oc_run.py --mode headless` or `tools/scenario-authoring/run_tests.py`.
3. **Graphical capture**: hidden 1× background window capture via `tools/oc_run.py --mode gui` (full-landscape `world:` and/or viewport+HUD `screen:`) or `run_tests.py --mode capture`. Visually inspect the PNGs for spawn safety, placement, material borders, and readability.

Never report a syntax or headless pass as visual/interactive verification.

## Building binaries

Configure once with `python3 tools/worktree_setup.py`, then build `ninja -C build openclonk openclonk-server c4script`.

## Running scenarios (`tools/oc_run.py`)

```sh
# Headless deterministic run
python3 tools/oc_run.py --mode headless --unthrottled --seed 1 --frames 200 path/MyScenario.ocs

# Hidden background GUI run capturing full landscape + live HUD
python3 tools/oc_run.py --mode gui --unthrottled --seed 1 \
  --actions "f120:world:map.png;f120:screen:hud.png;f125:quit" path/MyScenario.ocs
```

Add `--quit-on-gameover` to exit cleanly as soon as `GameOver()` triggers.

## Frame-scheduled behavior fixtures (`run_tests.py`)

Copy [Behavior.ocs](../examples/Behavior.ocs/) to a new unpacked `.ocs` and schedule `SAAssert` cases with `SATestRun` from `Initialize()` (see [AuthoringTests.c](../examples/Behavior.ocs/System.ocg/AuthoringTests.c)).

```sh
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --output build/scenario-tests/bounce-headless
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --mode capture --output build/scenario-tests/bounce-capture
```

- Pass `--capture-frame N` if a capture suite needs more than 60 frames.
- For a scenario inside an `.ocf`, pass `--context-root` covering the outermost required `.ocf`.
- Native examples for larger suites: [LiquidContainer](../../../planet/Tests.ocf/LiquidContainer.ocs/Script.c), [AI](../../../planet/Tests.ocf/AI.ocs/Script.c), [Issues assertion helpers](../../../planet/Issues.ocf/System.ocg/Testing.c).
