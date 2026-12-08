# Materials, textures, and custom material packs

Read when changing terrain behavior, material appearance, map indices, digging output, or liquids. Next: [maps](maps.md), [landscape objects](landscape-objects.md). Return to [task router](../AGENTS.md).

## Keep three identities separate

- A **material** (`Earth`) defines physics and reactions in an `.ocm` file.
- A **texture** (`earth_root`) defines appearance. `Earth-earth_root` is a material–texture pair.
- A **TexMap index** selects that pair in a bitmap. It is not the runtime material number returned by `Material("Earth")`.

Use `Material("Name")` / [GetMaterial](../../../docs/sdk/script/fn/GetMaterial.xml) for physical-material queries and [GetTexture](../../../docs/sdk/script/fn/GetTexture.xml) for texture queries. Do not compare a bitmap byte directly with `Material(...)`.

The [standard TexMap](../../../planet/Material.ocg/TEXMAP.TXT) includes earth 28/29/30, rock 50/51, granite 40/42, coal 54, ore 36, gold 45, ruby 60, and amethyst 61. Read the current file instead of copying these as an eternal registry. Two indices may intentionally map to one pair.

**TexMap line order matters:** the engine expands materials in table order, not numeric-index order. Later expansions overlap earlier ones. Preserve the standard order unless intentionally changing border layering. A palette that looks correct in an image editor may still render wrong if the mapping order or chunk settings changed. See [material documentation](../../../docs/sdk/material/index.xml) and [map-to-landscape code](../../../src/landscape/C4Landscape.cpp).

## Add scenario-local material safely

1. Create `YourScenario.ocs/Material.ocg/`; leave the global pack untouched for a scenario-specific change.
2. Copy the closest existing `.ocm`; give new material a unique `Name`. For a deliberate local override, retain the original name and document the changed behavior.
3. Add `TexMap.txt`. Normally start from the standard table, preserve its mappings/order, and add a free index for the new pair. Include `OverloadMaterials` and `OverloadTextures` to continue loading underlying definitions and textures.
4. Do not assume those flags merge the parent's TexMap entries: `InitMaterialTexture` loads the mapping table from the **first** source and reads only continuation flags from subsequent sources. Preserve every mapping required by static bitmaps.
5. Reuse an existing texture first; otherwise supply the texture and optional normal/shape files. Test the material in a tiny scenario before using it across a large map.

Inspect [VolcanoEscapeEx's pack](../../../planet/Parkour.ocf/VolcanoEscapeEx.ocs/Material.ocg/) for a new `StableLava` using existing `lava_red`, and [HotIce's pack](../../../planet/Arena.ocf/HotIce.ocs/Material.ocg/) for local material overrides plus new `BlackIce` / `BlackWater`. Loader authority: [C4Game::InitMaterialTexture](../../../src/game/C4Game.cpp), [C4TextureMap](../../../src/landscape/C4Texture.cpp).

## Choose physical behavior deliberately

| Requirement | Fields / examples to inspect |
| --- | --- |
| Diggable terrain | `DigFree`, `Dig2Object`, `Dig2ObjectRatio`, `Dig2ObjectCollect`; [Earth](../../../planet/Material.ocg/Earth.ocm) |
| Mining by blasting | `BlastFree`, `Blast2Object`, `Blast2ObjectRatio`, `Blast2PXSRatio`; [Ruby](../../../planet/Material.ocg/Ruby.ocm) |
| Solid versus liquid | `Density`: ≥50 solid; 25–49 liquid; also `Instable`, `MaxSlide`, `MaxAirSpeed`; [Water](../../../planet/Material.ocg/Water.ocm) |
| Fire / corrosion | `Inflammable`, `Incendiary`, `Corrode`, `Corrosive`; [Lava](../../../planet/Material.ocg/Lava.ocm), [Acid](../../../planet/Material.ocg/Acid.ocm) |
| Melting, freezing, conversion | `AboveTempConvert*`, `BelowTempConvert*`, `InMatConvert*`; [Ice](../../../planet/Material.ocg/Ice.ocm), [Water](../../../planet/Material.ocg/Water.ocm) |
| Native enlarged edge shape | `Shape`, `MinShapeOverlap`, texture `_Shape.png`; [Granite](../../../planet/Material.ocg/Granite.ocm) |

The [OCM reference](../../../docs/sdk/material/ocm.xml) is useful but has stale fields. Check `C4MaterialCore::CompileFunc` in [C4Material.cpp](../../../src/landscape/C4Material.cpp) for accepted names: this checkout uses `Dig2ObjectCollect`, not the documented `Dig2ObjectRequest`; the accepted flat-top shape name is `TopFlat`. Do not invent fields based on prose.

## Slime terrain that yields bouncing blocks

Make slime terrain and slime blocks separate systems. Terrain can be diggable solid `Slime`; set `Dig2Object` to a real loaded custom object ID. `Dig2ObjectRatio` controls how much removed material accumulates before creating an object. Start with `Dig2ObjectCollect=0` when blocks should remain loose in the world. Implement bouncing on the object's collision/velocity behavior, not by assuming terrain pixels are rigid blocks. The [dig-output implementation](../../../src/landscape/C4Landscape.cpp) shows creation, `OnDugOut`, and optional collection. Test output count, collision response and inventory behavior separately. A material referencing an absent object ID does not implement that object.

For loose-pixel chemistry, `.ocm` supports `[Reaction]` sections, including script reactions. Read the [reaction reference](../../../docs/sdk/material/ocm.xml) and [engine reaction implementation](../../../src/landscape/C4Material.cpp) before using them; callbacks can run very frequently. Prefer simple physical fields or object behavior when they express the design.

## Texture assets

Use power-of-two tile dimensions and exact filenames. Optional normal maps are named `texture_NRM.jpg`; shape maps `texture_Shape.png`. Shape colors are exact IDs, not artwork: no antialiasing, transparent outside shapes, and follow the documented wrapping/size constraints. Preserve native edge rendering; inspect at gameplay scale, not only a full-map thumbnail. See [texture-shape specification](../../../docs/sdk/material/index.xml).
