# Native OpenClonk scenario authoring

Read only the task routes you need. Use this checkout's SDK, engine and working scenarios as the authority; rules describe native OpenClonk, not a separate editor format.

| Task | Read |
| --- | --- |
| Turn a rough idea into a playable brief | [Discovery dialogue](rules/discovery.md) → [scenario structure](rules/scenario-structure.md) |
| Create/edit a scenario; spawn players; add goals | [Scenario structure](rules/scenario-structure.md) → [gameplay](rules/gameplay.md) |
| Scripted, bitmap or declarative terrain | [Maps](rules/maps.md) |
| Materials, textures, digging products, local material packs | [Materials](rules/materials.md) |
| Populate a landscape | [Landscape objects](rules/landscape-objects.md) |
| Write or debug C4Script | [Scripting](rules/scripting.md) → [callbacks](rules/callbacks.md) |
| Create a custom item, creature or building | [Custom objects](rules/custom-objects.md) → [scripting](rules/scripting.md) |
| Timed behavior, effects and cleanup | [Effects](rules/effects.md) |
| Save/load and editor serialization | [Saving](rules/saving.md) |
| NPC interaction and dialogue | [Dialogue](rules/dialogue.md) |
| Sounds and music | [Audio](rules/audio.md) |
| Check files or script syntax without starting a game | [Validation](rules/validation.md) |
| Test behavior, capture screenshots, launch for a player | [Testing](rules/testing.md) |
| Record a new discovery or repair these rules | [Maintenance](rules/maintenance.md) |

## Always

- Keep authoring scenarios unpacked (`.ocs` directories); pack only when requested.
- Inspect parent `.ocf` resources and local `System.ocg`, `.ocd`, `Material.ocg` before editing.
- Prefer an existing definition/library and the closest native example. Check actual signatures before calling unfamiliar functions.
- Distinguish authoring sources from generated output. Do not bypass a generator's ownership checks.
- Choose the smallest meaningful validation tier. Syntax success does not prove linking, material resolution, physics or playability.
- Preserve other running games and player profiles. Test with isolated state; report what passed and what remains untested.

[Tool commands and examples](README.md)
