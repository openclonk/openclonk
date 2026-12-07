# Fast checks before launching

[Task router](../AGENTS.md)

Read this for broken script syntax, bitmap exports, missing scenario files, or quick iteration. Next: [runtime tests and captures](testing.md), [scripts](scripting.md), [maps](maps.md), [materials](materials.md).

## Run the narrowest check

From the repository root:

```sh
# Structural preflight only; Python standard library, no engine or graphics.
python3 tools/scenario-authoring/check.py path/MyScenario.ocs

# Real C4Script parser, still no game launch or script execution.
python3 tools/scenario-authoring/check.py path/MyScenario.ocs --syntax
python3 tools/scenario-authoring/check.py path/MyObject.ocd --syntax
python3 tools/scenario-authoring/check.py path/Script.c --syntax

# Machine-readable result, nonzero exit when an error is found.
python3 tools/scenario-authoring/check.py path/MyScenario.ocs --syntax --json
```

- Keep scenarios unpacked. The checker deliberately does not unpack or modify groups.
- Build the parser if absent: `cmake --build build --target c4script`. Use `--c4script /absolute/path/c4script` for another build.
- Read every warning. A PASS means the selected checks found no errors; warnings describe unresolved dependency or material questions.
- Run syntax checks before expensive landscape generation or graphical launches. Do not substitute delimiter matching or regex for the actual parser.

## What the checks establish

| Check | Establishes | Does not establish |
| --- | --- | --- |
| Structure | Scenario.txt readability, definition IDs, map file headers, bitmap pair dimensions | Every field name/value is valid; all installed dependencies resolve |
| Bitmap | Uncompressed 8-bit Windows BMP, complete palette/pixels, real indices excluding row padding | Visual quality, reachability, in-game texture availability |
| TexMap comparison | Used indices against nearest unpacked local/parent TexMap, otherwise stock TexMap; legacy Map.bmp masks IFT bit | Complete engine material-resource resolution or script-added mappings |
| `c4script --check` | Actual language grammar in each `.c` file | Includes/appends resolve; functions/constants/IDs exist; callbacks execute correctly |
| Engine test | Loaded definitions and execution assertions | Unexercised paths or full playability |

Compression other than BI_RGB is reported as skipped pixel validation, not falsely accepted as a fully inspected image. MapBg.bmp alone gets a warning; it is optional with MapFg.bmp. Map.c alongside a bitmap is valid because it can edit the loaded map. If both Map.bmp and MapFg.bmp exist, the legacy map is tried first.

For custom dependency arrangements, choose the texture table explicitly:

```sh
python3 tools/scenario-authoring/check.py path/MyScenario.ocs \
  --texmap path/effective/Material.ocg/TexMap.txt
```

A missing `[Head]` section is a warning: minimal native scenarios such as [Random.ocs](../../../planet/Tests.ocf/Random.ocs/Scenario.txt) legitimately use engine defaults. Missing mapping entries are warnings because scripts can add mappings. A local TexMap is not automatically merged with the stock numeric table. Verify inheritance and missing texture/material warnings with the engine before shipping.

## The standalone parser's important limitation

[`C4ScriptMain.cpp`](../../../src/script/C4ScriptMain.cpp) supports `--check` / `-c`. [`C4ScriptStandalone.cpp`](../../../src/script/C4ScriptStandalone.cpp) loads/preparses without `ScriptEngine.Link()` in check mode. Unknown engine calls therefore intentionally pass grammar checking.

Older builds call `ClearC4Script()` before returning `ScriptEngine.errCnt`, allowing a syntax error to print `ERROR:` and still exit zero. This checkout fixes that by preserving the counter before cleanup, with the `c4script_check_exit` CTest regression. The wrapper still checks diagnostic output **and** exit status so older binaries cannot silently pass. It runs each file by basename in that file's directory because `RunFile()` searches a C4Group rooted at the working directory.

Do not use plain `c4script file.c` as a scenario validator: it links a standalone environment and calls `Main()`. It neither loads the scenario's object/material libraries nor offers the game world needed by engine-bound functions.

## Verify the checker itself

```sh
python3 -m unittest discover -s tools/scenario-authoring/tests -p test_check.py -v
```

Tests cover RGB/truncated maps, padding, legacy/high indices, modern indices, foreground/background size mismatches, custom TexMap selection, missing definition IDs, actual parser errors with zero exit status, unknown-symbol limitations, and proof that check mode does not execute an infinite-loop `Main()`.
