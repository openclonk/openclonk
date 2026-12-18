# Custom object definitions

[Task router](../AGENTS.md)

Always read [Wrapping](wrapping.md) when creating or editing objects.

Read when adding a tool, collectible, creature, building, goal or helper. Prerequisites: [scripting](scripting.md), [callbacks](callbacks.md). For a diggable substance also read [materials](materials.md); for ongoing behavior read [effects](effects.md).

- Start from the smallest existing definition with the needed behavior. Use a scenario-local `MyObject.ocd/` until reuse across scenarios is established. Nested `.ocd` folders can organize definitions; folder names do not substitute for `DefCore.txt` IDs.
- Choose a unique `id` and load its dependencies through the scenario's definition groups. A custom object that includes a library or references `Clonk`, `Rock` or a particle definition needs those definitions loaded.
- Separate definition settings, instance state and world placement. `DefCore.txt` defines geometry/category/vertices; `Script.c` provides behavior and properties; `Objects.c` or scenario initialization places instances.
- Keep new definitions unpacked so an agent can inspect scripts and assets. Use a valid visible `Graphics.png` (or existing resolution-suffixed sprite convention) for a first prototype. Mesh objects additionally need correctly referenced meshes, skeletons, materials and textures. An object that links successfully may still be invisible or have broken animation.
- Match Width/Height/Offset and vertices to artwork. The collision vertices, category, mass and collectible state determine behavior; a pretty sprite alone is not a physics definition.
- `#include` shares script behavior, not an entire asset folder. Copy/reference the assets and DefCore settings you actually need. Use [appendto](scripting.md) instead when only modifying an existing definition in one scenario.
- Reuse native item libraries for stackability, carry-heavy behavior or construction. Read their required properties and callbacks before including them; do not duplicate inventory or construction protocols ad hoc.
- Implement editor serialization for custom settings and links ([saving](saving.md)). Include object placement, interaction, collision and cleanup checks ([testing](testing.md)).

## Choose an example by behavior

| Need | Existing definition / contract |
| --- | --- |
| Small collectible with impact callback | [resource Rock](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Rock.ocd/Script.c), [DefCore](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Rock.ocd/DefCore.txt) |
| Gem, sale hooks, timed particles | [Ruby](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Ruby.ocd/Script.c) |
| Tool use / deployed companion object | [Balloon](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Balloon.ocd/Script.c), [BalloonDeployed](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Balloon.ocd/BalloonDeployed.ocd/Script.c) |
| Stackable inventory / heavy carry | [Stackable library](../../../planet/Objects.ocd/Libraries.ocd/Stackable.ocd/Script.c), [CarryHeavy library](../../../planet/Objects.ocd/Libraries.ocd/CarryHeavy.ocd/Script.c) |
| Mining tool | [Pickaxe](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Pickaxe.ocd/Script.c) |
| Construction and required materials | [Constructor library](../../../planet/Objects.ocd/Libraries.ocd/Constructor.ocd/Script.c), [ConstructionSite](../../../planet/Objects.ocd/Structures.ocd/ConstructionSite.ocd/Script.c) |
| Goal controlled by scenario logic | [ScriptGoal](../../../planet/Objects.ocd/Goals.ocd/ScriptGoal.ocd/Script.c), [Goal library](../../../planet/Objects.ocd/Libraries.ocd/Goal.ocd/Script.c) |
| Definition fields / physical contact | [DefCore reference](../../../docs/sdk/definition/defcore.xml), [vertices](../../../docs/sdk/definition/vertices.xml), [contact flags](../../../docs/sdk/definition/cnat.xml) |
| Mesh / animation / actions | [meshes](../../../docs/sdk/definition/meshes.xml), [animations](../../../docs/sdk/definition/animations.xml), [ActMap](../../../docs/sdk/definition/actmap.xml) |
