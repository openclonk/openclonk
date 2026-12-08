# OpenClonk 3D Asset Modernization & Export Pipeline

Tools for migrating legacy Blender 2.48–2.79 assets to modern Blender (4.5 LTS / 5.0+),
reconstructing missing `.blend` sources from compiled Ogre `.mesh`/`.skeleton` files,
and exporting modern `.blend` assets back into OpenClonk via glTF 2.0 (`.glb`).

## Scripts

- **`migrate_blends.py`** — Batch-migrates legacy `.blend` files using **Blender 4.5 LTS**
  with `load_ui=False` (avoiding 2.49 UI crashes while converting pre-2.50 IPO curves
  into modern Actions/F-Curves) and upgrades Blender Internal materials to Principled BSDF.
  ```sh
  /path/to/Blender45 --background --factory-startup \
    --python tools/asset-modernize/migrate_blends.py -- \
    --src /path/to/openclonk-resources/models \
    --dst /path/to/modernized_models \
    --planet planet \
    --report migration_report.json
  ```

- **`ogre_to_blend.py`** — Reconstructs a modern `.blend` (geometry, UVs, Principled BSDF
  materials, full `Armature` with Y-up → Z-up + bone roll alignment, vertex weights, and
  all animation `Actions`) directly from a compiled `.ocd` directory's `.mesh` + `.skeleton`
  + `Scene.material`.
  ```sh
  /path/to/Blender --background --factory-startup \
    --python tools/asset-modernize/ogre_to_blend.py -- \
    --ocd planet/Objects.ocd/Animals.ocd/Bat.ocd \
    --out Bat.blend
  ```

- **`glb_to_ogre.py`** — Pure-Python (stdlib-only) glTF 2.0 `.glb` → OpenClonk Ogre binary
  `.mesh` (`[MeshSerializer_v1.41]`) + `.skeleton` (`[Serializer_v1.10]`). Normalizes
  Blender Frame-1 animation timestamps to `t = 0.0` and preserves material and action names
  verbatim.

- **`export_asset.py`** — One-command exporter (`.blend` → `.glb` → `.mesh` + `.skeleton`)
  leaving existing `Scene.material` files untouched:
  ```sh
  python3 tools/asset-modernize/export_asset.py path/to/WoodenCabin.blend \
    --out-dir planet/Objects.ocd/Structures.ocd/WoodenCabin.ocd \
    --skeleton-name WoodenCabin.skeleton
  ```
