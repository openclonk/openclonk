# Scenario structure and lifecycle

[Routes](../AGENTS.md) · [Maps](maps.md) · [Gameplay](gameplay.md) · [Testing](testing.md)

For wrapping or planet scenarios, read [Wrapping](wrapping.md).

## Start from a compatible example

- Small deterministic experiment: [Behavior.ocs](../examples/Behavior.ocs/) and its local custom object/test cases.
- Procedural mining world: [GoldRush](../../../planet/Worlds.ocf/GoldRush.ocs/).
- Scripted mission/NPCs: [TreasureHunt](../../../planet/Missions.ocf/TreasureHunt.ocs/).
- Player onboarding: [Tutorial01](../../../planet/Tutorials.ocf/Tutorial01.ocs/).
- Existing feature tests: [Tests.ocf](../../../planet/Tests.ocf/) and [Issues.ocf](../../../planet/Issues.ocf/).

Copy deliberately. Parent `.ocf` folders can contribute scripts/definitions; a scenario copied out of its folder can behave differently. Avoid copying a large mission and deleting files until it seems to run. A `.ocs` is a group, which can be an editable directory or packed archive. Keep directories for authoring.

## Files and responsibilities

| File/group | Responsibility |
| --- | --- |
| `Scenario.txt` | INI-style head, definitions, players, landscape/weather/game settings |
| `Title.txt`, `DescUS.txt`, `Title.png` | Browser presentation; inspect neighboring scenarios for format |
| `StringTblUS.txt` (other languages similarly) | Localized strings referenced as `$Key$` in scripts |
| `Map.c`, map BMPs, `Landscape.txt` | Terrain inputs; [map loading/precedence](maps.md) |
| `Objects.c` | Editor-generated or hand-authored `InitializeObjects()` fixed placements |
| `Script.c` | Scenario callbacks and gameplay orchestration |
| `System.ocg/*.c` | Scenario-local global helpers and `#appendto` modifications |
| Local `.ocd` | Custom definition(s), [objects](custom-objects.md) |
| `Material.ocg` | Local [material and texture pack](materials.md) |
| `ParameterDefs.txt`, `Teams.txt` | Declared scenario parameters and team settings |
| Sound/music resources | [Audio](audio.md), including package scope and naming |

Authoritative format: [scenario components](../../../docs/sdk/scenario/index.xml), [Scenario.txt](../../../docs/sdk/scenario/scenario.xml), and [engine compiler](../../../src/landscape/C4Scenario.cpp). An INI value can be a randomized four-number range rather than a single integer; do not normalize it to a scalar accidentally.

## Initialization and player readiness

- Use `[Definitions] Definition1=Objects.ocd` when relying on native objects. Include other packs only when needed. Verify local definition dependencies.
- `NoInitialize=true` skips automatic vegetation, buried objects, animals, environment, rules/goals and `PostInitMap`. It does **not** skip `Objects.c` / `InitializeObjects()` or scenario `Initialize()`. Explicitly create the intended crew, tools and structures or define `static const PlayerStarts = { Crew = [[Clonk, 1]] };` in Script.c.
- `InitializeMap` is map context, not a normal scenario object-placement callback.
- Keep fixed placement in `InitializeObjects()` and orchestration in `Initialize()`. The engine handles their lifecycle; do not call `InitializeObjects()` again yourself. See [C4Game.cpp](../../../src/game/C4Game.cpp) and [callbacks](callbacks.md).
- Put per-player logic in `InitializePlayer(proplist player)`. Obtain actual player/crew references; don't assume player 0, a user player, or a crew member exists. Script players may also initialize.
- Launch via `tools/oc_ctl.py` or `tools/oc_run.py` (handles dummy `.ocp` player creation, relative paths, and live unpacked `planet/` loading even on macOS). An empty viewport with no player is not a successful playtest.
- Scenario and `planet/` script changes need no engine rebuild—use `oc_ctl.py reload <ID> --kind def` or `reload --kind scenario`.

## Parameters and completion

Declare tunable values in `ParameterDefs.txt` before using them. Consult [parameter example](../../../planet/Tests.ocf/Parameters.ocs/) and [SDK](../../../docs/sdk/scenario/ParameterDefs.xml). Test defaults and an explicit override. Treat goals, respawn, hostility and economy as [gameplay](gameplay.md), not decorations in the map.

## Delivery

Leave an unpacked scenario, a short play/rebuild note, and relevant test commands/evidence. State what is provisional and which assets do not exist. If generated, identify the source and regenerate through its tool. For saves, follow [save/load rules](saving.md) before promising persistent progress.
