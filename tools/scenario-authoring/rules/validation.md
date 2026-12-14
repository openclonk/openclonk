# Fast checks before launching

[Task router](../AGENTS.md) · [Testing](testing.md)

```sh
python3 tools/scenario-authoring/check.py path/MyScenario.ocs --syntax [--json]
python3 tools/scenario-authoring/check.py path/MyObject.ocd --syntax
python3 tools/scenario-authoring/check.py path/Script.c --syntax
```

- Build the standalone parser with `ninja -C build c4script` (override path with `--c4script`).
- Keep scenarios unpacked; the checker does not unpack packed groups.
- `--syntax` runs `c4script --check`, which validates C4Script grammar only — it does **not** run `ScriptEngine.Link()`, so unknown functions, constants, or IDs pass until verified in the engine.
- Do not run plain `c4script file.c` on scenario scripts (that links a standalone environment and executes `Main()`).
- Pass `--texmap path/to/TexMap.txt` if a scenario uses a custom non-local material table.
- Read every warning (`MapBg.bmp` without `MapFg.bmp`, both `Map.bmp` and `MapFg.bmp`, unmapped BMP indices, missing `[Head]`).

## Inspect linked scripts

Start a paused session with the scenario you want to inspect. Its libraries and scenario overrides determine which functions are available.

```sh
python3 tools/oc_ctl.py start --mode headless --build build --paused planet/Tests.ocf/ProfileSlice.ocs
python3 tools/oc_ctl.py defs --creator Rock
python3 tools/oc_ctl.py script-info Clonk_Generic
python3 tools/oc_ctl.py script-info Clonk --callback CheckStuck
python3 tools/oc_ctl.py check-actions Clonk
python3 tools/oc_ctl.py check-actions
python3 tools/oc_ctl.py stop
```

- `defs --creator` lists definitions in editor order with localized group paths, including zero-size definitions unless hidden by `HideInCreator`. Use `defs --all` for the complete registry. Both support filtering by name, ID or category.
- `script-info` lists sources in compiler order and the loaded definitions that depend on the queried script, including transitive includes. The source roles describe where a script appears in that flattened order. With `--callback`, the first implementation is active and the rest follow the overload chain. An empty list means the name did not resolve. Native functions have no source location.
- `check-actions` exits with status 1 for unresolved string callbacks in `StartCall`, `PhaseCall`, `EndCall` or `AbortCall`. It skips optional `~` names and phase hooks with zero delay. Omit the ID to check every loaded definition. Check the JSON for missing callbacks or a command error.
- Both commands inspect the current definition state without executing callbacks. Repeat after reloading. Instance-specific functions and changes to individual objects' action maps are outside this check.
- For a live controller batch, use `{"cmd":"script_info","definition":"Clonk","callback":"CheckStuck"}` or `{"cmd":"check_actions"}`. Run `python3 tools/ci_script_inspection.py build` for the headless regression test.
