#!/usr/bin/env python3
"""Universal OpenClonk multi-object / multi-material baker + exporter.

Joins visible meshes (optionally filtered to a collection), bakes Cycles
Diffuse + Ambient Occlusion into a single texture matching Scene.material,
and delegates .blend -> .glb -> Ogre .mesh + .skeleton to export_asset.py.

Never modifies the input .blend file.

Usage:
  python3 tools/mesh/bake_and_export.py path/to/model.blend \
    --out-dir planet/Objects.ocd/Structures.ocd/WoodenCabin.ocd \
    --collection 01_Remodel_Work \
    --skeleton-name WoodenCabin.skeleton
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import export_asset


def parse_scene_materials(mat_path: pathlib.Path) -> list[tuple[str, str | None]]:
    """Parse Ogre Scene.material into a list of (material_name, first_texture_or_None)."""
    if not mat_path.is_file():
        return []
    raw = mat_path.read_text(encoding="utf-8", errors="replace")
    # Strip // line comments
    text = re.sub(r"//[^\n]*", "", raw)
    # Match top-level `material <name> [: parent] { ... }`
    results: list[tuple[str, str | None]] = []
    pos = 0
    header_re = re.compile(
        r'(?m)^\s*material\s+(?:"([^"]+)"|([^\s:{]+))(?:\s*:\s*(?:"[^"]+"|[^\s{]+))?\s*\{'
    )
    while True:
        m = header_re.search(text, pos)
        if not m:
            break
        mname = (m.group(1) or m.group(2) or "").strip()
        # Walk braces to find matching closing brace of this material block
        depth = 1
        i = m.end()
        n = len(text)
        while i < n and depth > 0:
            ch = text[i]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            i += 1
        body = text[m.end() : i - 1]
        tex_m = re.search(r'(?m)^\s*texture\s+(?:"([^"]+)"|(\S+))', body)
        tex = (tex_m.group(1) or tex_m.group(2)).strip() if tex_m else None
        results.append((mname, tex))
        pos = i
    return results


def choose_target_material(
    scene_mats: list[tuple[str, str | None]],
    out_dir_stem: str,
    preserve: set[str],
    explicit_mat: str | None,
    explicit_tex: str | None,
) -> tuple[str, str]:
    """Choose (material_name, texture_name) safely, refusing ambiguous auto-detection."""
    by_name = {m: t for m, t in scene_mats}
    if explicit_mat:
        tex = explicit_tex or by_name.get(explicit_mat) or f"{explicit_mat}.jpg"
        return explicit_mat, tex

    candidates = [(m, t) for m, t in scene_mats if m not in preserve and t is not None]
    if not candidates:
        return out_dir_stem, explicit_tex or f"{out_dir_stem}.jpg"

    if len(candidates) == 1:
        m, t = candidates[0]
        return m, explicit_tex or t

    # Prefer exact case-insensitive match with the .ocd directory stem (e.g. Foundry.ocd -> Foundry)
    stem_matches = [(m, t) for m, t in candidates if m.lower() == out_dir_stem.lower()]
    if len(stem_matches) == 1:
        m, t = stem_matches[0]
        return m, explicit_tex or t

    cand_desc = ", ".join(f"{m} ({t})" for m, t in candidates)
    raise RuntimeError(
        f"Ambiguous Scene.material in {out_dir_stem}.ocd: multiple textured materials found "
        f"[{cand_desc}]. Pass --material-name (and/or --preserve-materials) explicitly."
    )


BLENDER_BAKE_SCRIPT = r'''
import json
import os
import sys
import bpy
import bmesh


def _deselect_all():
    for o in list(bpy.context.selected_objects):
        o.select_set(False)


def _find_socket(sockets, identifier, fallback_idx):
    for s in sockets:
        if getattr(s, "identifier", None) == identifier:
            return s
    return sockets[fallback_idx]


def _ensure_use_nodes(mat):
    if hasattr(mat, "use_nodes") and not mat.use_nodes:
        mat.use_nodes = True


def _splice_ao_into_material(mat, ao_strength, ao_dist):
    """Temporarily multiply Cycles AO into Principled BSDF Base Color if not already present."""
    if ao_strength <= 0.0 or not mat or not mat.node_tree:
        return
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    if any(n.type == "AMBIENT_OCCLUSION" for n in nodes):
        return
    bsdf = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf is None:
        return
    base_in = bsdf.inputs.get("Base Color")
    if base_in is None:
        return

    ao = nodes.new("ShaderNodeAmbientOcclusion")
    ao.samples = 16
    ao.inputs["Distance"].default_value = ao_dist

    ramp = nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.25
    ramp.color_ramp.elements[0].color = (0.14, 0.11, 0.09, 1.0)
    ramp.color_ramp.elements[1].position = 0.92
    ramp.color_ramp.elements[1].color = (1.0, 1.0, 1.0, 1.0)
    links.new(ao.outputs["AO"], ramp.inputs["Fac"])

    mix = nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    mix.blend_type = "MULTIPLY"
    fac_in = _find_socket(mix.inputs, "Factor_Float", 0)
    a_in = _find_socket(mix.inputs, "A_Color", 6)
    b_in = _find_socket(mix.inputs, "B_Color", 7)
    res_out = _find_socket(mix.outputs, "Result_Color", 2)

    fac_in.default_value = ao_strength
    if base_in.is_linked:
        src_socket = base_in.links[0].from_socket
        links.remove(base_in.links[0])
        links.new(src_socket, a_in)
    else:
        a_in.default_value = tuple(base_in.default_value)

    links.new(ramp.outputs["Color"], b_in)
    links.new(res_out, base_in)


def _find_armature_for_meshes(src_meshes, pool):
    arms = set()
    for o in src_meshes:
        if o.parent and o.parent.type == "ARMATURE":
            arms.add(o.parent)
        for mod in o.modifiers:
            if mod.type == "ARMATURE" and mod.object and mod.object.type == "ARMATURE":
                arms.add(mod.object)
    if not arms:
        for o in pool:
            if o.type == "ARMATURE" and o.visible_get():
                arms.add(o)
    if len(arms) > 1:
        names = sorted(a.name for a in arms)
        raise RuntimeError(f"Found multiple armatures ({names}); OpenClonk supports at most one skeleton per mesh")
    return next(iter(arms), None)


def _warn_missing_images(materials, preserve):
    warnings = []
    seen = set()
    for mat in materials:
        if not mat or mat.name in preserve or mat.name in seen or not mat.node_tree:
            continue
        seen.add(mat.name)
        for n in mat.node_tree.nodes:
            if n.type == "TEX_IMAGE" and n.image is not None:
                img = n.image
                if img.packed_file is None and img.filepath:
                    abs_p = bpy.path.abspath(img.filepath)
                    if not os.path.isfile(abs_p):
                        warnings.append(f"Material '{mat.name}' references missing image: {img.filepath} ({abs_p})")
    return warnings


def run():
    cfg_path = sys.argv[sys.argv.index("--") + 1]
    with open(cfg_path, "r", encoding="utf-8") as f:
        cfg = json.load(f)

    collection_name = cfg["collection"]
    material_name = cfg["material_name"]
    texture_out = cfg["texture_out"]
    blend_out = cfg["blend_out"]
    preserve = set(cfg["preserve_materials"])
    uv_mode = cfg["uv_mode"]
    resolution = int(cfg["resolution"])
    samples = int(cfg["samples"])
    ao_strength = float(cfg["ao_strength"])
    ao_dist = float(cfg["ao_distance"])
    default_bone = cfg["default_bone"]
    jpg_quality = int(cfg["quality"])
    mesh_obj_name = cfg["mesh_obj_name"]
    dry_run = bool(cfg["dry_run"])

    if bpy.context.active_object and bpy.context.active_object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")

    if collection_name:
        col = bpy.data.collections.get(collection_name)
        if col is None:
            raise RuntimeError(f"Collection '{collection_name}' not found in .blend")
        pool = list(col.all_objects)
    else:
        pool = list(bpy.context.scene.objects)

    src_meshes = [
        o for o in pool
        if o.type == "MESH" and o.visible_get() and len(o.data.polygons) > 0
    ]
    if not src_meshes:
        scope = f"collection '{collection_name}'" if collection_name else "scene"
        raise RuntimeError(f"No visible non-empty mesh objects found in {scope}")

    arm = _find_armature_for_meshes(src_meshes, pool)
    if default_bone and arm is None:
        raise RuntimeError(f"--default-bone '{default_bone}' was specified, but no armature was found")

    bone_names = [b.name for b in arm.data.bones] if arm else []
    fallback_bone = None
    if arm and bone_names:
        if default_bone:
            if default_bone not in bone_names:
                raise RuntimeError(f"--default-bone '{default_bone}' not found in armature bones {bone_names}")
            fallback_bone = default_bone
        else:
            deform_roots = [b.name for b in arm.data.bones if b.parent is None and b.use_deform]
            roots = [b.name for b in arm.data.bones if b.parent is None]
            deforms = [b.name for b in arm.data.bones if b.use_deform]
            fallback_bone = (deform_roots or roots or deforms or bone_names)[0]

    src_mats = [m for o in src_meshes for m in o.data.materials if m]
    img_warnings = _warn_missing_images(src_mats, preserve)
    for w in img_warnings:
        print(f"WARNING: {w}", file=sys.stderr)

    if dry_run:
        print(json.dumps({
            "dry_run": True,
            "source_objects": [o.name for o in src_meshes],
            "material": material_name,
            "texture": texture_out,
            "armature": arm.name if arm else None,
            "default_bone": fallback_bone,
            "warnings": img_warnings,
        }))
        return

    # Put armature in REST pose & disable ARMATURE modifiers before evaluating so meshes are never double-deformed
    prev_pose_pos = None
    if arm is not None:
        prev_pose_pos = arm.data.pose_position
        arm.data.pose_position = "REST"
    disabled_arm_mods = []
    for src in src_meshes:
        for mod in src.modifiers:
            if mod.type == "ARMATURE" and mod.show_viewport:
                mod.show_viewport = False
                disabled_arm_mods.append(mod)

    bpy.context.view_layer.update()
    depsgraph = bpy.context.evaluated_depsgraph_get()

    export_col = bpy.data.collections.new("__OC_BakeExport__")
    bpy.context.scene.collection.children.link(export_col)

    dups = []
    for src in src_meshes:
        eval_obj = src.evaluated_get(depsgraph)
        mesh_copy = bpy.data.meshes.new_from_object(
            eval_obj, preserve_all_data_layers=True, depsgraph=depsgraph
        )
        dup = bpy.data.objects.new(f"{src.name}__bake", mesh_copy)
        dup.matrix_world = src.matrix_world.copy()
        export_col.objects.link(dup)

        # Preserve bone parenting (e.g. Windmill wings) or fall back to root bone
        obj_bone = None
        if arm is not None:
            if src.parent == arm and src.parent_type == "BONE" and src.parent_bone in bone_names:
                obj_bone = src.parent_bone
            else:
                obj_bone = fallback_bone

        if obj_bone is not None:
            valid_indices = set()
            for bn in bone_names:
                vg = dup.vertex_groups.get(bn)
                if vg is not None:
                    valid_indices.add(vg.index)
            vg_fb = dup.vertex_groups.get(obj_bone) or dup.vertex_groups.new(name=obj_bone)
            valid_indices.add(vg_fb.index)
            unweighted = [
                v.index for v in dup.data.vertices
                if not any(g.group in valid_indices and g.weight > 0.0 for g in v.groups)
            ]
            if unweighted:
                vg_fb.add(unweighted, 1.0, "REPLACE")
        dups.append(dup)

    # Restore source armature state
    for mod in disabled_arm_mods:
        mod.show_viewport = True
    if arm is not None and prev_pose_pos is not None:
        arm.data.pose_position = prev_pose_pos

    _deselect_all()
    for d in dups:
        d.select_set(True)
    bpy.context.view_layer.objects.active = dups[0]
    if len(dups) > 1:
        bpy.ops.object.join()

    baked_obj = bpy.context.view_layer.objects.active
    baked_obj.name = mesh_obj_name
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    me = baked_obj.data
    preserved_indices = {
        i for i, m in enumerate(me.materials) if m and m.name in preserve
    }

    if uv_mode == "existing":
        bake_uv = me.uv_layers.get("UVMap_Bake") or me.uv_layers.active
        if bake_uv is None:
            raise RuntimeError("--uv-mode existing requested, but mesh has no UV map")
        bake_uv_name = bake_uv.name
        me.uv_layers.active = bake_uv
    else:
        bake_uv = me.uv_layers.new(name="UVMap_Bake")
        if bake_uv is None:
            raise RuntimeError("Cannot create UVMap_Bake: mesh already has Blender's maximum of 8 UV maps")
        bake_uv_name = bake_uv.name
        me.uv_layers.active = bake_uv

        # Select only non-preserved faces cleanly via bmesh in FACE select mode
        bm = bmesh.new()
        bm.from_mesh(me)
        bm.select_mode = {"FACE"}
        for v in bm.verts:
            v.select = False
        for e in bm.edges:
            e.select = False
        for f in bm.faces:
            f.select = f.material_index not in preserved_indices
        bm.select_flush_mode()
        bm.to_mesh(me)
        bm.free()

        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_mode(type="FACE")
        bpy.ops.uv.smart_project(angle_limit=1.1519, island_margin=0.02, correct_aspect=True)
        bpy.ops.object.mode_set(mode="OBJECT")

    tex_fname = os.path.basename(texture_out)
    is_png = tex_fname.lower().endswith(".png")
    bake_img = bpy.data.images.new(tex_fname, width=resolution, height=resolution, alpha=is_png)
    bake_img.colorspace_settings.name = "sRGB"

    # Throwaway 1x1 image for preserved, node-less, or empty slots so Cycles bake never errors
    dummy_img = bpy.data.images.new("__OC_BakeDummy__", width=1, height=1, alpha=False)
    dummy_mat = None

    temp_nodes = []
    seen_mats = set()
    for slot_idx, mat in enumerate(list(me.materials)):
        if mat is None:
            if dummy_mat is None:
                dummy_mat = bpy.data.materials.new("__OC_BakeEmptySlot__")
                _ensure_use_nodes(dummy_mat)
            me.materials[slot_idx] = dummy_mat
            mat = dummy_mat

        if mat.name in seen_mats:
            continue
        seen_mats.add(mat.name)

        _ensure_use_nodes(mat)
        nodes = mat.node_tree.nodes
        if mat.name in preserve or mat == dummy_mat:
            target_img = dummy_img
        else:
            _splice_ao_into_material(mat, ao_strength, ao_dist)
            target_img = bake_img

        img_node = nodes.new("ShaderNodeTexImage")
        img_node.image = target_img
        img_node.location = (600, 300)
        for n in nodes:
            n.select = False
        img_node.select = True
        nodes.active = img_node
        temp_nodes.append((nodes, img_node))

    # Hide everything except baked_obj so reference meshes do not occlude AO
    for o in bpy.data.objects:
        if o != baked_obj:
            o.hide_render = True
            o.hide_viewport = True

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = False
    scene.render.bake.margin = 8
    scene.render.bake.use_clear = True

    _deselect_all()
    baked_obj.select_set(True)
    bpy.context.view_layer.objects.active = baked_obj

    bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"})

    for nodes, img_node in temp_nodes:
        nodes.remove(img_node)

    os.makedirs(os.path.dirname(texture_out), exist_ok=True)
    bake_img.filepath_raw = texture_out
    if is_png:
        bake_img.file_format = "PNG"
        bake_img.save()
    else:
        bake_img.file_format = "JPEG"
        scene.render.image_settings.quality = jpg_quality
        try:
            bake_img.save(quality=jpg_quality)
        except TypeError:
            bake_img.save()

    # Build clean final material (avoid colliding with a preserved material name)
    if material_name in preserve:
        raise RuntimeError(f"Target material '{material_name}' is also listed in --preserve-materials")
    final_mat = bpy.data.materials.new("__OC_FinalBakedTemp__")
    _ensure_use_nodes(final_mat)
    # Free the exact target material name if an old unpreserved source material held it
    old_mat = bpy.data.materials.get(material_name)
    if old_mat is not None and old_mat != final_mat:
        old_mat.name = f"{material_name}__src_old"
    final_mat.name = material_name

    nodes = final_mat.node_tree.nodes
    links = final_mat.node_tree.links
    nodes.clear()
    out_n = nodes.new("ShaderNodeOutputMaterial")
    bsdf = nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.85
    tex_n = nodes.new("ShaderNodeTexImage")
    tex_n.image = bake_img
    links.new(tex_n.outputs["Color"], bsdf.inputs["Base Color"])
    links.new(bsdf.outputs["BSDF"], out_n.inputs["Surface"])

    # Remap non-preserved polygons to final_mat
    preserved_mats = [m for m in me.materials if m and m.name in preserve]
    poly_mat_names = [
        (me.materials[p.material_index].name if p.material_index < len(me.materials) and me.materials[p.material_index] else None)
        for p in me.polygons
    ]
    me.materials.clear()
    me.materials.append(final_mat)
    for pm in preserved_mats:
        me.materials.append(pm)
    name_to_idx = {m.name: i for i, m in enumerate(me.materials)}
    for p, mname in zip(me.polygons, poly_mat_names):
        p.material_index = name_to_idx[mname] if mname in preserve else 0

    # Keep baked UV map as active UVMap (re-fetch after Edit Mode to avoid stale pointers)
    bake_uv = me.uv_layers.get(bake_uv_name)
    if bake_uv is not None:
        me.uv_layers.active = bake_uv
        bake_uv.active_render = True
        for uv in list(me.uv_layers):
            if uv.name != bake_uv_name and not uv.name.startswith("."):
                try:
                    me.uv_layers.remove(uv)
                except RuntimeError:
                    pass
        bake_uv = me.uv_layers.get(bake_uv_name)
        if bake_uv is not None:
            bake_uv.name = "UVMap"
    me.update()

    # Re-attach Armature if present and strip all non-export objects
    if arm is not None:
        arm.hide_viewport = False
        arm.hide_render = False
        baked_obj.parent = arm
        mod = baked_obj.modifiers.new("Armature", "ARMATURE")
        mod.object = arm

    for o in list(bpy.data.objects):
        if o not in (baked_obj, arm):
            bpy.data.objects.remove(o, do_unlink=True)

    bpy.ops.wm.save_as_mainfile(filepath=blend_out)
    print(json.dumps({
        "baked_blend": blend_out,
        "texture": texture_out,
        "material": material_name,
        "source_objects": len(src_meshes),
        "verts": len(me.vertices),
        "faces": len(me.polygons),
        "armature": arm.name if arm else None,
        "default_bone": fallback_bone,
        "preserved_materials": sorted(m.name for m in preserved_mats),
        "warnings": img_warnings,
    }))


run()
'''


def main() -> None:
    ap = argparse.ArgumentParser(
        description="Bake multi-object/multi-material Blender asset (Diffuse + AO) and export to OpenClonk .ocd"
    )
    ap.add_argument("blend", help="Source .blend file (never modified)")
    ap.add_argument("--out-dir", required=True, help="Target .ocd directory")
    ap.add_argument(
        "--collection",
        default=None,
        help="Optional Blender collection to bake (default: all visible meshes in scene)",
    )
    ap.add_argument("--mesh-name", default="Graphics.mesh", help="Output mesh filename (default: Graphics.mesh)")
    ap.add_argument("--skeleton-name", default=None, help="Output skeleton filename (e.g. WoodenCabin.skeleton)")
    ap.add_argument(
        "--material-name",
        default=None,
        help="Target Ogre material name (auto-detected from Scene.material if omitted)",
    )
    ap.add_argument(
        "--texture-name",
        default=None,
        help="Output texture filename in --out-dir (auto-detected from Scene.material if omitted)",
    )
    ap.add_argument(
        "--preserve-materials",
        default="",
        help="Comma-separated material names to leave unbaked (e.g. Metal,MetalFlow)",
    )
    ap.add_argument(
        "--uv-mode",
        choices=("smart", "existing"),
        default="smart",
        help="UV unwrapping for baked sheet: 'smart' (Smart UV Project) or 'existing' (UVMap_Bake / active UV)",
    )
    ap.add_argument("--resolution", type=int, default=1024, help="Baked texture resolution (default: 1024)")
    ap.add_argument("--samples", type=int, default=32, help="Cycles bake samples (default: 32)")
    ap.add_argument(
        "--ao",
        type=float,
        default=0.65,
        help="Auto-injected Cycles AO strength for materials without an AO node (0 to disable, default: 0.65)",
    )
    ap.add_argument("--ao-distance", type=float, default=4.5, help="Cycles AO ray distance (default: 4.5)")
    ap.add_argument(
        "--default-bone",
        default=None,
        help="Bone name for unweighted vertices when an Armature is present (default: first deform root bone)",
    )
    ap.add_argument("--quality", type=int, default=92, help="JPEG quality 1-100 (default: 92)")
    ap.add_argument("--bake-only", action="store_true", help="Only bake texture & .blend; skip Ogre mesh export")
    ap.add_argument("--dry-run", action="store_true", help="Inspect selection, material, texture, and rig without writing files")
    ap.add_argument("--verbose", action="store_true", help="Print Blender output during bake")
    ap.add_argument("--keep-baked-blend", default=None, help="Optional path to keep the intermediate baked .blend")
    ap.add_argument("--blender", default=None, help="Path to Blender executable (also honors $BLENDER)")
    args = ap.parse_args()

    blend_path = pathlib.Path(args.blend).resolve()
    out_dir = pathlib.Path(args.out_dir).resolve()
    blender = export_asset.find_blender(args.blender or os.environ.get("BLENDER"))
    preserve = [s.strip() for s in args.preserve_materials.split(",") if s.strip()]
    preserve_set = set(preserve)

    scene_mats = parse_scene_materials(out_dir / "Scene.material")
    material_name, texture_name = choose_target_material(
        scene_mats, out_dir.stem, preserve_set, args.material_name, args.texture_name
    )
    texture_final = out_dir / texture_name

    # Validate chosen & preserved materials against Scene.material (warn on mismatch)
    if scene_mats:
        scene_mat_map = {m: t for m, t in scene_mats}
        if material_name not in scene_mat_map:
            print(
                f"WARNING: material '{material_name}' not found in {out_dir / 'Scene.material'} "
                f"(available: {list(scene_mat_map.keys())})",
                file=sys.stderr,
            )
        elif scene_mat_map[material_name] and scene_mat_map[material_name] != texture_name:
            print(
                f"WARNING: Scene.material '{material_name}' references texture '{scene_mat_map[material_name]}', "
                f"but writing '{texture_name}'",
                file=sys.stderr,
            )
        for pm in preserve:
            if pm not in scene_mat_map:
                print(
                    f"WARNING: preserved material '{pm}' not found in {out_dir / 'Scene.material'}",
                    file=sys.stderr,
                )

    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = pathlib.Path(tmp)
        baked_blend = (
            pathlib.Path(args.keep_baked_blend).resolve()
            if args.keep_baked_blend
            else tmp_dir / f"{blend_path.stem}_baked.blend"
        )
        if baked_blend.exists() and not args.dry_run:
            baked_blend.unlink()
        baked_blend.parent.mkdir(parents=True, exist_ok=True)

        # Bake texture to a temp file first so a failed export never leaves out_dir half-updated
        texture_tmp = tmp_dir / texture_name
        script_path = tmp_dir / "oc_bake_driver.py"
        script_path.write_text(BLENDER_BAKE_SCRIPT, encoding="utf-8")

        cfg_path = tmp_dir / "oc_bake_cfg.json"
        cfg = {
            "collection": args.collection,
            "material_name": material_name,
            "texture_out": str(texture_final if args.dry_run else texture_tmp),
            "blend_out": str(baked_blend),
            "preserve_materials": preserve,
            "uv_mode": args.uv_mode,
            "resolution": args.resolution,
            "samples": args.samples,
            "ao_strength": args.ao,
            "ao_distance": args.ao_distance,
            "default_bone": args.default_bone,
            "quality": args.quality,
            "mesh_obj_name": out_dir.stem,
            "dry_run": args.dry_run,
        }
        cfg_path.write_text(json.dumps(cfg), encoding="utf-8")

        proc = subprocess.run(
            [
                blender,
                "--background",
                "--factory-startup",
                "--python-exit-code",
                "1",
                str(blend_path),
                "--python",
                str(script_path),
                "--",
                str(cfg_path),
            ],
            capture_output=True,
            text=True,
        )
        if args.verbose and proc.stdout:
            print(proc.stdout, file=sys.stderr)
        if proc.stderr:
            # Forward warnings from Blender script
            for line in proc.stderr.splitlines():
                if line.startswith("WARNING:") or args.verbose:
                    print(line, file=sys.stderr)

        bake_info = None
        for line in reversed(proc.stdout.splitlines()):
            line = line.strip()
            if line.startswith("{") and line.endswith("}"):
                try:
                    bake_info = json.loads(line)
                    break
                except json.JSONDecodeError:
                    pass

        if proc.returncode != 0 or bake_info is None:
            print(proc.stdout)
            print(proc.stderr, file=sys.stderr)
            raise RuntimeError(f"Blender bake failed (exit {proc.returncode})")

        if args.dry_run:
            print(json.dumps(bake_info, indent=2))
            return

        if not baked_blend.is_file() or not texture_tmp.is_file():
            raise RuntimeError("Blender bake completed without producing expected output files")

        if args.bake_only:
            out_dir.mkdir(parents=True, exist_ok=True)
            shutil.move(str(texture_tmp), str(texture_final))
            bake_info["texture"] = str(texture_final)
            print(json.dumps({"bake": bake_info}, indent=2))
            return

        exp_cmd = [
            sys.executable,
            str(pathlib.Path(__file__).resolve().parent / "export_asset.py"),
            str(baked_blend),
            "--out-dir",
            str(out_dir),
            "--mesh-name",
            args.mesh_name,
            "--blender",
            blender,
        ]
        if args.skeleton_name:
            exp_cmd += ["--skeleton-name", args.skeleton_name]

        exp_proc = subprocess.run(exp_cmd, capture_output=True, text=True)
        if exp_proc.returncode != 0:
            print(exp_proc.stdout)
            print(exp_proc.stderr, file=sys.stderr)
            raise RuntimeError(f"export_asset.py failed (exit {exp_proc.returncode})")

        # Move baked texture into out_dir only after mesh export succeeds
        shutil.move(str(texture_tmp), str(texture_final))
        bake_info["texture"] = str(texture_final)

        export_info = (
            json.loads(exp_proc.stdout)
            if exp_proc.stdout.strip().startswith("{")
            else exp_proc.stdout.strip()
        )
        print(json.dumps({"bake": bake_info, "export": export_info}, indent=2))


if __name__ == "__main__":
    main()
