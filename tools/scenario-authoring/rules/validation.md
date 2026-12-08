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
