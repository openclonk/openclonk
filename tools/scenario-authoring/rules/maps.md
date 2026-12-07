# Maps: choose a representation, keep its coordinates explicit

Read when creating terrain, changing map generation, or debugging map size. Next: [materials and textures](materials.md), [landscape objects](landscape-objects.md). Return to [task router](../AGENTS.md).

## Choose the smallest useful representation

| Need | Use | Working example / reference |
| --- | --- | --- |
| Exact authored terrain with separate backgrounds | Indexed `MapFg.bmp` + `MapBg.bmp` | [KillTracing](../../../planet/Tests.ocf/KillTracing.ocs/), [scenario components](../../../docs/sdk/scenario/index.xml) |
| Preserve an existing single-map scenario | Indexed `Map.bmp`; high bit encodes underground | [Movement](../../../planet/Tests.ocf/Movement.ocs/) |
| Seeded terrain, parameterized size, reusable generation | `Map.c`, `#include Library_Map`, `InitializeMap(proplist map)` | [GoldRush](../../../planet/Worlds.ocf/GoldRush.ocs/Map.c), [map API](../../../docs/sdk/script/MapScript.xml) |
| Modify a legacy declarative generator | `Landscape.txt` | [Cavern](../../../planet/Parkour.ocf/Cavern.ocs/Landscape.txt), [language reference](../../../docs/sdk/scenario/MapCreatorS2.xml) |
| Preserve an exact saved/editor landscape | Its existing landscape data and `ExactLandscape` setting | [landscape loading](../../../src/landscape/C4Landscape.cpp), [Scenario.txt fields](../../../docs/sdk/scenario/scenario.xml) |

Do not convert an existing representation merely for convenience. Do not leave an accidental old `Map.bmp` beside intended `MapFg.bmp`: the engine checks `Map.bmp` first. Without an exact landscape it tries `Map.bmp`, then `MapFg.bmp`, then `Landscape.txt`; **`Map.c` can subsequently modify a loaded map**. These are not universally mutually exclusive. See `C4Landscape::Init` in the [engine](../../../src/landscape/C4Landscape.cpp).

## Static-map rules

- Write indexed 8-bit BMPs. Palette **indices**, not displayed RGB colors, select TexMap entries. Do not quantize/reorder the palette after assigning indices.
- `Map.bmp`: 0–127 are base references; 128–255 reuse them with the underground bit. Split `MapFg.bmp` / `MapBg.bmp`: full byte indices are available; do **not** add 128. Index 0 represents empty/sky. See [materials](materials.md).
- Match foreground/background dimensions. Missing `MapBg.bmp` makes the engine generate a default background; supply it explicitly when cave walls or open sky matter.
- A 120×80 map with `MapZoom=4` becomes a 480×320 landscape. Object coordinates and runtime landscape queries use landscape pixels; `Map.c` operates in map pixels. Name variables accordingly (`map_x`, `world_x`).
- Preserve sufficient passage width/headroom after enlargement. Native chunking changes boundaries: a mathematically open bitmap passage can become too tight in-game.
- Leave `FlatChunkShapes=0` (default) for natural terrain. It suppresses both material chunk geometry and texture shapes when set to 1. Use 1 only for deliberately exact flat geometry, not as a general rendering fix.

## Dynamic-map rules

- Include `Library_Map`; use `Resize`, not assignments to `Wdt/Hgt`. Return `true` from successful `InitializeMap`.
- For a generated map with no bitmap input, the engine starts `InitializeMap` with the evaluated `[Landscape]` dimensions from `Scenario.txt`. Keep those dimensions by omitting `Resize`. For example, `MapWidth=72`, `MapHeight=180,12,168,192`, and `MapZoom=4` produce a 288-pixel-wide landscape with a height of 672–768 pixels. The four-number form is base, random deviation, minimum, and maximum. Call `Resize` early when script or scenario parameters should choose the size, as in [Flooded Veins](../../../planet/Worlds.ocf/FloodedVeins.ocs/Map.c). See the [map initialization](../../../src/landscape/C4MapScript.cpp) and [dimension evaluation](../../../src/landscape/C4Scenario.cpp) code.
- Anchor bottom caves and borders to `map.Hgt`, and center them with `map.Wdt / 2`. In the scenario script, anchor the corresponding finish marker to `LandscapeHeight()` and `LandscapeWidth()`. Convert any fixed floor thickness from map pixels to landscape pixels using the configured `MapZoom`. Check the player spawn and finish clearance at both size extremes.
- Treat `Map.c` as a map-generation context. Put normal objects and gameplay initialization in `Objects.c` / `Script.c`, after landscape generation.
- Use a host mask to keep seams and textures inside the intended rock/soil region. Apply `MAPALGO_Turbulence` to broad geometry; use multiple scales rather than uniform speckles.
- Never read and overwrite the same layer through a drawing algorithm; `Duplicate()` the source first. See [MapScript layers](../../../docs/sdk/script/MapScript.xml).
- Use seeded engine randomness; test multiple seeds and supported `SCENPAR_*` sizes. A fixed screenshot is not proof of all generated layouts.
- Check water containment and accessible terrain after drawing. `Library_Map` offers `FixLiquidBorders`; understand its intended corrections before applying it.

Start from the small [starter Map.c](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/skills/openclonk-scenarios/assets/starter.ocs/Map.c). For richer terrain, study [GoldRush's material masks](../../../planet/Worlds.ocf/GoldRush.ocs/Map.c), [IronPeak's mountain crust](../../../planet/Worlds.ocf/IronPeak.ocs/Map.c), and the [Library_Map implementation](../../../planet/Objects.ocd/Libraries.ocd/Map.ocd/Script.c).

## Before declaring a map done

Check dimensions, index resolution, spawn clearance, traversable entrances, playable surface routes, mineral access, liquid leaks, and background walls. Inspect an actual engine screenshot: colors in a source bitmap are not rendered terrain. For natural maps, intermingle earth textures, rock textures and granite; cluster resources with quiet stretches; vary seam length and thickness. Explicitly sparse/flat designs override these defaults. See [reference scenarios and screenshots](https://github.com/SvenTwo/openclonk_scenarios/blob/main/tools/agentic-editing/design/terrain-reference-study.md).

Runtime edits use landscape-space APIs such as [DrawMaterialQuad](../../../docs/sdk/script/fn/DrawMaterialQuad.xml), [DrawMap](../../../docs/sdk/script/fn/DrawMap.xml), [InsertMaterial](../../../docs/sdk/script/fn/InsertMaterial.xml), and [ExtractMaterialAmount](../../../docs/sdk/script/fn/ExtractMaterialAmount.xml). Read each API's foreground/background and coordinate semantics before carving or replacing terrain.
