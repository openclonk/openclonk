# Native scenario authoring kit

Start at [AGENTS.md](AGENTS.md) for task-specific rules. This kit supports native OpenClonk scenarios and custom definitions.

## Quick checks (no running game)

```sh
python3 tools/scenario-authoring/check.py path/to/Scenario.ocs
python3 tools/scenario-authoring/check.py path/to/Scenario.ocs --syntax
python3 tools/scenario-authoring/check.py path/to/Custom.ocd --syntax
```

`--syntax` uses the real standalone `c4script --check` parser; it does not link a scenario or execute gameplay. Use `--c4script build-authoring-headless/c4script` for an alternate binary. Read [validation scope](rules/validation.md) before treating a pass as a playtest. Python tools use only the standard library.

Build the lightweight parser with `cmake --build build --target c4script --parallel 8`. The parser exit-status fix has its own upstream-friendly regression test:

```sh
ctest --test-dir build-authoring-headless -R c4script_check_exit --output-on-failure
```

## Real behavior tests

The [Behavior.ocs fixture](examples/Behavior.ocs/) creates a custom object and checks that a real physics collision invokes its bounce callback. Copy it, write small `SAAssert` cases, and schedule them with `SATestRun`. Fixtures remain unpacked and inspectable.

```sh
cmake -S . -B build-authoring-headless -DHEADLESS_ONLY=ON \
  -DUSE_COCOA=OFF -DUSE_SDL_MAINLOOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-authoring-headless --target openclonk-server c4script --parallel 8
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --output build/scenario-tests/bounce-headless
```

The runner uses a copy, isolated configuration, bounded runtime and explicit success/failure markers. It checks process and native logs. A test that never finishes fails. `--context-root` preserves inherited `.ocf` dependencies; `--engine` selects another built engine. See [testing](rules/testing.md).

## Graphical results

```sh
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --mode capture --player '/absolute/path/to/Player.ocp' \
  --output build/scenario-tests/bounce-capture
```

Capture requires this checkout's `--world-smoke` flag in the graphical engine. Cases must complete by frame 55; capture occurs at frame 60 and quits five frames later. The output includes `landscape.png`, copied test inputs, logs and `result.json`. Use headless mode for longer tests; use interactive play for controls/UI/audio. No tool silently creates a player or stops another running game.

## Maintain the kit

```sh
python3 -m unittest discover -s tools/scenario-authoring/tests -v
python3 tools/scenario-authoring/check_links.py
```

[Maintenance rules](rules/maintenance.md) explain how to add source-verified knowledge, examples and regressions without turning the entry point into a manual. Generated run output belongs in ignored build directories. Do not commit private player profiles.
