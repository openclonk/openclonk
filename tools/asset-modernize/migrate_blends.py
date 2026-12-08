#!/usr/bin/env python3
"""Batch-migrate legacy OpenClonk .blend files (2.48–2.79) to modern Blender (4.5 LTS+).

Must be run via Blender 4.5 LTS for pre-2.50 rigged files so legacy IPO animation
curves are converted into modern Actions/F-Curves instead of being dropped:

  /path/to/Blender45 --background --factory-startup \
    --python tools/asset-modernize/migrate_blends.py -- \
    --src /path/to/openclonk-resources/models \
    --dst /path/to/migrated_models \
    --planet /path/to/openclonk/planet \
    --report /path/to/migration_report.json
"""
import argparse
import gzip
import json
import os
import pathlib
import sys
import bpy

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import normalize_blend


def read_blend_version(path: pathlib.Path) -> str:
    raw = path.read_bytes()[:16]
    if raw[:2] == b"\x1f\x8b":
        with gzip.open(path, "rb") as f:
            raw = f.read(16)
    if raw[:7] == b"BLENDER":
        ver_str = raw[9:12].decode("ascii", errors="replace")
        if ver_str.isdigit():
            v = int(ver_str)
            return f"{v // 100}.{v % 100:02d}"
    return "unknown"


def find_fallback_texture(src_dir: pathlib.Path, mat_name: str, planet_dir: pathlib.Path | None) -> pathlib.Path | None:
    """Find the most likely existing diffuse texture beside the .blend file."""
    exts = (".png", ".jpg", ".jpeg", ".tga", ".bmp")
    candidates = [
        p for p in sorted(src_dir.iterdir())
        if p.is_file()
        and p.suffix.lower() in exts
        and not any(k in p.stem.lower() for k in ("_uv", "_render", "render", "_nrm", "normal", "icon", "overlay"))
    ]
    if len(candidates) == 1:
        return candidates[0]
    mat_l = mat_name.lower()
    for c in candidates:
        if c.stem.lower() == mat_l or mat_l in c.stem.lower() or c.stem.lower() in mat_l:
            return c
    return candidates[0] if candidates else None


def resolve_existing_image(src_dir: pathlib.Path, img: bpy.types.Image) -> pathlib.Path | None:
    if img.packed_file:
        return None  # already packed inside the .blend
    raw_path = bpy.path.abspath(img.filepath)
    if raw_path and os.path.isfile(raw_path):
        return pathlib.Path(raw_path)
    # Try basename next to the source .blend
    base = pathlib.Path(img.filepath.replace("\\", "/")).name
    if base:
        local = src_dir / base
        if local.is_file():
            return local
        # Try case-insensitive match in src_dir
        for p in src_dir.iterdir():
            if p.is_file() and p.name.lower() == base.lower():
                return p
    return None


def upgrade_materials_to_principled(src_dir: pathlib.Path, planet_dir: pathlib.Path | None) -> list[dict]:
    """Convert legacy Blender Internal materials into Principled BSDF node trees."""
    upgraded = []
    # Collect images already loaded in the .blend (skipping generated/UV grids)
    existing_images = [
        img for img in bpy.data.images
        if img.source in ("FILE", "GENERATED") and (img.packed_file or img.filepath)
    ]

    for mat in bpy.data.materials:
        if mat.is_grease_pencil:
            continue
        mat.use_nodes = True
        nt = mat.node_tree

        # Check if material already has a wired Principled BSDF with an Image Texture
        principled = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
        has_img_link = False
        if principled and principled.inputs["Base Color"].is_linked:
            src_node = principled.inputs["Base Color"].links[0].from_node
            has_img_link = src_node.type == "TEX_IMAGE" and src_node.image is not None

        chosen_img = None
        if not has_img_link:
            # Prefer an image already referenced by a TEX_IMAGE node, else match from bpy.data.images or src_dir
            for n in nt.nodes:
                if n.type == "TEX_IMAGE" and n.image is not None:
                    chosen_img = n.image
                    break
            if chosen_img is None and len(existing_images) == 1:
                chosen_img = existing_images[0]
            if chosen_img is None:
                mat_l = mat.name.lower()
                for img in existing_images:
                    if mat_l in img.name.lower() or pathlib.Path(img.name).stem.lower() in mat_l:
                        chosen_img = img
                        break
            if chosen_img is not None:
                resolved = resolve_existing_image(src_dir, chosen_img)
                if resolved:
                    chosen_img.filepath = str(resolved)
            else:
                fb = find_fallback_texture(src_dir, mat.name, planet_dir)
                if fb is not None:
                    chosen_img = bpy.data.images.load(str(fb), check_existing=True)

            # Rebuild clean Principled BSDF node graph
            base_col = tuple(mat.diffuse_color[:4]) if hasattr(mat, "diffuse_color") else (0.8, 0.8, 0.8, 1.0)
            nt.nodes.clear()
            out = nt.nodes.new("ShaderNodeOutputMaterial")
            out.location = (300, 0)
            bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
            bsdf.location = (0, 0)
            bsdf.inputs["Base Color"].default_value = base_col
            bsdf.inputs["Roughness"].default_value = 0.85
            if "Specular IOR Level" in bsdf.inputs:
                bsdf.inputs["Specular IOR Level"].default_value = 0.15
            nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

            if chosen_img is not None:
                tex = nt.nodes.new("ShaderNodeTexImage")
                tex.location = (-320, 0)
                tex.image = chosen_img
                nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])

        upgraded.append({
            "material": mat.name,
            "image": chosen_img.name if chosen_img else (
                principled.inputs["Base Color"].links[0].from_node.image.name if has_img_link else None
            ),
        })
    return upgraded


def migrate_one(src_path: pathlib.Path, dst_path: pathlib.Path, planet_dir: pathlib.Path | None) -> dict:
    src_ver = read_blend_version(src_path)
    info = {
        "src": str(src_path),
        "dst": str(dst_path),
        "src_version": src_ver,
        "status": "ok",
        "error": None,
        "meshes": [],
        "armatures": [],
        "actions": [],
        "materials": [],
    }
    try:
        # load_ui=False is critical: skips legacy 2.49 window/screen DNA that crashes modern Blender.
        # Some 2.49 files emit a non-fatal RuntimeError for dropped legacy texture node groups even
        # though all meshes/armatures/actions loaded cleanly.
        try:
            bpy.ops.wm.open_mainfile(filepath=str(src_path), load_ui=False)
        except RuntimeError as e:
            if "invalid embedded node group" in str(e) and len(bpy.data.objects) > 0:
                info["warning"] = str(e)
            else:
                raise

        info["materials"] = upgrade_materials_to_principled(src_path.parent, planet_dir)

        for obj in bpy.data.objects:
            if obj.type == "MESH":
                me = obj.data
                info["meshes"].append({
                    "name": obj.name,
                    "verts": len(me.vertices),
                    "polys": len(me.polygons),
                    "uvs": [u.name for u in me.uv_layers],
                    "vgroups": len(obj.vertex_groups),
                })
            elif obj.type == "ARMATURE":
                arm = obj.data
                info["armatures"].append({
                    "name": obj.name,
                    "bones": len(arm.bones),
                    "bone_names": [b.name for b in arm.bones[:20]],
                })

        for act in bpy.data.actions:
            fcurves = len(act.fcurves) if hasattr(act, "fcurves") else 0
            frame_range = [round(act.frame_range[0], 2), round(act.frame_range[1], 2)]
            info["actions"].append({
                "name": act.name,
                "fcurves": fcurves,
                "frame_range": frame_range,
            })

        dst_path.parent.mkdir(parents=True, exist_ok=True)
        # Copy companion textures next to dst_path if dst != src, then normalize paths to //relative
        if dst_path.parent != src_path.parent:
            for p in src_path.parent.iterdir():
                if p.is_file() and p.suffix.lower() in (".png", ".jpg", ".jpeg", ".tga", ".bmp"):
                    target_tex = dst_path.parent / p.name
                    if not target_tex.exists():
                        import shutil as _shutil
                        _shutil.copy2(p, target_tex)
        info["normalizations"] = normalize_blend.normalize_current_scene(dst_path.parent)
        bpy.ops.wm.save_as_mainfile(filepath=str(dst_path), compress=True)
        info["lint_issues"] = normalize_blend.lint_current_scene(dst_path)
    except Exception as e:
        info["status"] = "error"
        info["error"] = str(e)
    return info


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, help="Source .blend file or directory")
    ap.add_argument("--dst", required=True, help="Output .blend file or directory")
    ap.add_argument("--planet", default=None, help="Optional path to OpenClonk planet/ dir")
    ap.add_argument("--filter", default=None, help="Optional substring filter on relative paths")
    ap.add_argument("--report", default=None, help="Optional JSON report output path")
    args = ap.parse_args(argv)

    src = pathlib.Path(args.src).resolve()
    dst = pathlib.Path(args.dst).resolve()
    planet_dir = pathlib.Path(args.planet).resolve() if args.planet else None

    if src.is_file():
        pairs = [(src, dst if dst.suffix.lower() == ".blend" else dst / src.name)]
    else:
        pairs = []
        for p in sorted(src.rglob("*.blend")):
            rel = p.relative_to(src)
            if args.filter and args.filter.lower() not in str(rel).lower():
                continue
            pairs.append((p, dst / rel))

    results = []
    for sp, dp in pairs:
        res = migrate_one(sp, dp, planet_dir)
        results.append(res)
        act_cnt = len(res["actions"])
        mesh_cnt = len(res["meshes"])
        arm_cnt = len(res["armatures"])
        print(f"[{res['status']:5s}] v{res['src_version']} {sp.name:28s} -> meshes={mesh_cnt} arms={arm_cnt} actions={act_cnt}")

    summary = {
        "blender_version": bpy.app.version_string,
        "total": len(results),
        "ok": sum(1 for r in results if r["status"] == "ok"),
        "errors": sum(1 for r in results if r["status"] != "ok"),
        "results": results,
    }
    if args.report:
        rp = pathlib.Path(args.report)
        rp.parent.mkdir(parents=True, exist_ok=True)
        rp.write_text(json.dumps(summary, indent=2))
    print(f"\nMigrated {summary['ok']}/{summary['total']} files with Blender {summary['blender_version']}")


if __name__ == "__main__":
    main()
