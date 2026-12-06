# Populate terrain with playable objects

Read when placing resources, vegetation, buildings or environmental objects. Next: [maps](maps.md), [materials](materials.md). Return to [task router](../AGENTS.md).

## Separate deposits from objects

A `Rock-rock` region is terrain; a `Rock` item is an object. A mineral vein need not contain pre-created ore objects: material mining rules can produce them. Buried loose Rock, Loam, and Firestone objects are a separate population pass. Do not count one as evidence that the other exists.

Use `Objects.c` for authored fixed placements and `Script.c` initialization for procedural ecology. Preserve editor-generated object relationships and property setup. Avoid creating the same placement twice through `InitializeObjects` and `Initialize`.

## Use the right placement helper

| Intent | Read / imitate |
| --- | --- |
| Fixed authored placement | [MineRescue Objects.c](../../../planet/Missions.ocf/MineRescue.ocs/Objects.c) |
| Buried resources in a material | [GoldRush Script.c](../../../planet/Worlds.ocf/GoldRush.ocs/Script.c): `PlaceObjects(Rock, count, "Earth")`, Firestone and Loam |
| Plant population with growth/placement rules | [Library_Plant::Place](../../../planet/Objects.ocd/Libraries.ocd/Plants.ocd/Plant.ocd/Script.c) |
| Search for a valid surface / cave wall | [FindLocation and Loc_* predicates](../../../planet/Objects.ocd/System.ocg/FindLocation.c) |
| Exact creation relative to bottom contact | [CreateObjectAbove](../../../docs/sdk/script/fn/CreateObjectAbove.xml) |
| Pick a known existing environmental definition | [Object catalogue](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/design/environment-catalogue.md) |

Read the actual definition's `Place` method before calling it; signatures and return types differ. Some helpers return arrays, others an object or count. Placement failure is normal and must be handled.

## Ground contact and survival

- Place in landscape coordinates after map enlargement. Use `CreateObjectAbove` or the object’s `GetBottom()` / shape semantics or the definition's helper instead of assuming `(x,y)` is its bottom center.
- Check the full footprint, headroom, substrate, and liquids—not only the center pixel. Trees, buildings, hanging plants and buried resources have different requirements.
- Use bounded searches and a declared fallback or failure. Do not move a requested object arbitrarily far merely to satisfy a count.
- Let definitions configure native activity/growth, then wait several frames and verify survival. An object may be created successfully and subsequently destroy itself, fall, drown, or enter another container.
- Record initial count separately from surviving count and surviving position. Verify important gameplay objects individually, not merely by global ID count.
- Keep spawn, essential routes and construction plots clear. Save space for player construction instead of filling every available surface.

For natural environments, use clustered plants and resources with varied sizes, density and gaps; respect biome and substrate. Study actual maps rather than distributing every catalogue entry uniformly. [GoldRush](../../../planet/Worlds.ocf/GoldRush.ocs/Script.c), [IronPeak](../../../planet/Worlds.ocf/IronPeak.ocs/Script.c), and [terrain reference study](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/design/terrain-reference-study.md) provide different distributions.

## Identify by ID, not folder name

The environment folder `Rock.ocd` declares **BigRock**, while the resource folder declares **Rock**. Inspect [environment DefCore](../../../planet/Objects.ocd/Environment.ocd/Rock.ocd/DefCore.txt) and [resource DefCore](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Rock.ocd/DefCore.txt). Check required `.ocd` packs in `Scenario.txt`; editor decoration and gameplay definitions can belong to different packs.

Keep initial objects distinct from runtime events. A buyer, enemy reinforcement, mined resource or payment drop may be created later; describe its trigger and test that trigger rather than placing a misleading initial stand-in.
