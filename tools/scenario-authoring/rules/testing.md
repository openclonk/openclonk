# Validate behavior and inspect results

[Routes](../AGENTS.md) · [Fast checks](validation.md) · [Callbacks](callbacks.md) · [Effects](effects.md)

## Choose a tier

1. **Structural scan**: files, map encoding, obvious definition/package mistakes. No game execution.
2. **Standalone parser**: real C4Script grammar via `c4script --check`. No scenario linking or physics.
3. **Headless fixture**: real engine linking, landscape/object creation, callbacks and frame-based assertions. No graphics/audio/input claims.
4. **Graphical capture**: same cases with a copied player and a full-landscape PNG. Check visibility, placement, material borders and readability yourself.
5. **Interactive play**: launch the intended source scenario with an actual player. Verify controls, menus, progression, completion and save/reload where relevant.

Never substitute a higher-tier label for what actually ran. A passing parse accepts unknown function names because it does not link them.

## Small behavior cases

Start with [Behavior.ocs](../examples/Behavior.ocs/). It includes a custom bouncing object, a deterministic map and [frame-scheduled assertions](../examples/Behavior.ocs/System.ocg/AuthoringTests.c). The fixture tests actual collision-driven `Hit`, not just a direct call to the callback.

Copy that fixture to a new unpacked `.ocs`, replace the tested behavior, and use `SATestRun` from `Initialize()`:

```c
SATestRun([
    {name="create object", frame=1, run=Scenario.TestCreate},
    {name="contact changes velocity", frame=45, run=Scenario.TestContact}
]);
```

- Cases run in listed order at absolute frame offsets after starting the harness. Keep frames increasing. Each function returns `true`; use `SAAssert(condition, "specific failure")` for assertions. Optional `cleanup` is a function called after the case.
- Keep transient test state in named variables. Create setup fixtures deliberately, then exercise the real callback/event path. Avoid asserting only that your own setup constants equal themselves.
- `SA_TEST_PASS` identifies each case; `SA_SUITE_PASS` means all scheduled cases completed without assertion failures. Engine errors in either native or process logs still fail the run.
- A thrown script error may interrupt the effect rather than complete the suite. The host detects engine errors, missing completion and timeouts; it never treats absence of failures as success.
- Test thresholds, negative cases, duplicate transactions, object deletion, ownership, unsupported inputs and cleanup as appropriate. Include native input/menus in a manual playtest if they are not exercised programmatically.
- Headless suites may take longer; capture suites in the current engine must finish by frame 55. The `--world-smoke` capture happens at frame 60 and quits five frames later. This is a checkout-specific flag, not an upstream universal API.

## Run commands (from repository root)

```sh
python3 tools/scenario-authoring/check.py tools/scenario-authoring/examples/Behavior.ocs --syntax
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --output build/scenario-tests/bounce-headless
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --mode capture --player '/absolute/path/to/Player.ocp' \
  --output build/scenario-tests/bounce-capture
```

Use a **new** output directory per run. `--engine` overrides the executable; `--timeout` bounds the whole run. The runner copies the fixture and player and uses isolated configuration/user data. It also copies source `System.ocg`: that group is opened before `--data` is processed. The host closes only its own headless process's stdin after results and terminates only its own process on timeout. Headless exit code 2 is normal when quitting without `GameOver`; required success/shutdown markers still apply.

For a scenario inside an `.ocf`, pass `--context-root` covering the outer required `.ocf` so inherited resources are copied too. The runner refuses silently dropping that context, symlinked source trees, and output inside its copy source. Do not choose the whole repository as context just to silence a warning.

A normal scenario without the test harness will **not** pass this runner. Add a dedicated test fixture or an explicitly authored test hook; the tool does not rewrite arbitrary `Initialize()` functions. Retain successful evidence as needed; run outputs are not source assets.

## Build the headless tools on this Mac checkout

```sh
cmake -S . -B build-authoring-headless -DHEADLESS_ONLY=ON \
  -DUSE_COCOA=OFF -DUSE_SDL_MAINLOOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-authoring-headless --target openclonk-server c4script --parallel 8
```

The server uses the console entry point, not `NSApplicationMain`. Headless-only builds avoid graphical bundle post-build actions. Other platforms may use `build/openclonk-server`; supply `--engine`. Base resources remain in `planet/`; there is no full game bundling requirement for these fixtures.

## Interactive launch and screenshot review

Use the existing [launcher](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/skills/openclonk-scenarios/scripts/launch.py): `--mode play --player /absolute/path/Player.ocp`, or `--mode editor` for authoring. Do not overwrite player profiles, stop another game, or pass no player and claim playability. Detailed [launch/data-path guidance](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/skills/openclonk-scenarios/references/launch-and-test.md) is engine-specific, not a Figma requirement.

Inspect `landscape.png` after capture: foreground/background, usable entrances, headroom, object visibility/contact, resource distribution, spawn safety and boundary behavior. Runtime object markers in a design are not proof objects survive engine initialization. Headless tests do not validate rendering or audio. Native examples for larger suites: [LiquidContainer](../../../planet/Tests.ocf/LiquidContainer.ocs/Script.c), [AI](../../../planet/Tests.ocf/AI.ocs/Script.c), [Issues assertion helpers](../../../planet/Issues.ocf/System.ocg/Testing.c).
