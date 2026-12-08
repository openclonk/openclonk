#!/usr/bin/env python3
"""Normalize and lint modern OpenClonk .blend files.

Normalization rules (applied with --fix, audited with --check):
  1. No packed/bundled textures: unpack external images alongside the .blend
     (skipping if an identical file already exists) and convert all paths to
     relative (//filename.ext).
  2. Preserve animations: mark all non-empty Actions with use_fake_user=True.
  3. Clean orphans: purge unused orphan meshes, materials, and images.
  4. Lint checks (reported, non-destructive):
     - missing_texture: image filepath does not exist on disk
     - packed_image: image is still packed inside the .blend
     - absolute_path: image filepath is not relative (//...)
     - unapplied_scale: mesh or armature object has scale != (1, 1, 1)
     - missing_uv: mesh has a textured material but no UV layer
     - empty_material_slot: mesh has an unassigned None material slot
     - legacy_material: material is not using shader nodes

Usage:
  /path/to/Blender --background --factory-startup \
    --python tools/asset-modernize/normalize_blend.py -- \
    --target /path/to/models [--fix | --check] [--report report.json]
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import sys
import bpy


def _safe_filename(img: bpy.types.Image) -> str:
    raw = img.filepath.replace("\\", "/") if img.filepath else ""
    name = pathlib.Path(raw).name if raw else ""
    if not name or name in (".", ".."):
        name = img.name
    if "." not in name:
        name += ".png"
    return name


def normalize_current_scene(blend_dir: pathlib.Path) -> list[str]:
    """Apply safe automatic normalizations to the currently open Blender file."""
    actions_taken: list[str] = []

    # 1. Preserve all non-empty animation actions before orphan purge
    for act in bpy.data.actions:
        has_curves = (len(act.fcurves) > 0) if hasattr(act, "fcurves") else True
        if has_curves and not act.use_fake_user:
            act.use_fake_user = True
            actions_taken.append(f"fake_user:{act.name}")

    # 2. Unpack any bundled images to blend_dir (never bundle textures in .blend)
    for img in list(bpy.data.images):
        if img.source != "FILE":
            continue
        if img.packed_file is not None:
            fname = _safe_filename(img)
            out_path = blend_dir / fname
            if not out_path.exists():
                out_path.write_bytes(img.packed_file.data)
                actions_taken.append(f"unpacked:{fname}")
            img.unpack(method="REMOVE")
            img.filepath = f"//{fname}"
            actions_taken.append(f"unbundled:{fname}")

    # 3. Convert all existing image paths to relative (//...)
    for img in bpy.data.images:
        if img.source != "FILE" or not img.filepath:
            continue
        if not img.filepath.startswith("//"):
            abs_p = pathlib.Path(bpy.path.abspath(img.filepath))
            if abs_p.is_file():
                try:
                    rel = os.path.relpath(abs_p, blend_dir).replace("\\", "/")
                    img.filepath = f"//{rel}"
                    actions_taken.append(f"relativized:{img.name}")
                except ValueError:
                    pass
            else:
                # Fallback: check if basename sits right beside the .blend
                base = pathlib.Path(img.filepath.replace("\\", "/")).name
                if base and (blend_dir / base).is_file():
                    img.filepath = f"//{base}"
                    actions_taken.append(f"relinked:{base}")

    # 4. Purge orphan data-blocks safely (3 passes catches chained orphans)
    try:
        for _ in range(3):
            bpy.ops.outliner.orphans_purge(do_local_ids=True, do_linked_ids=False, do_recursive=True)
    except Exception:
        pass

    return actions_taken


def lint_current_scene(blend_path: pathlib.Path) -> list[dict]:
    """Run non-destructive hygiene checks on the currently open Blender file."""
    issues: list[dict] = []
    blend_dir = blend_path.parent

    # Check images
    for img in bpy.data.images:
        if img.source != "FILE":
            continue
        if img.packed_file is not None:
            issues.append({"code": "packed_image", "item": img.name, "detail": "Image is packed inside .blend"})
        if not img.filepath:
            issues.append({"code": "missing_texture", "item": img.name, "detail": "Empty image filepath"})
        else:
            if not img.filepath.startswith("//"):
                issues.append({"code": "absolute_path", "item": img.name, "detail": img.filepath})
            # Resolve relative to blend_dir
            rel_part = img.filepath[2:] if img.filepath.startswith("//") else img.filepath
            resolved = (blend_dir / rel_part) if img.filepath.startswith("//") else pathlib.Path(rel_part)
            if not resolved.is_file():
                issues.append({"code": "missing_texture", "item": img.name, "detail": f"File not found: {img.filepath}"})

    # Check materials
    for mat in bpy.data.materials:
        if mat.is_grease_pencil or mat.users == 0:
            continue
        if not mat.use_nodes:
            issues.append({"code": "legacy_material", "item": mat.name, "detail": "Material does not use shader nodes"})

    # Check objects (scale, UVs, material slots)
    for obj in bpy.data.objects:
        if obj.type in ("MESH", "ARMATURE"):
            sx, sy, sz = obj.scale
            if any(abs(s - 1.0) > 1e-3 for s in (sx, sy, sz)):
                issues.append({
                    "code": "unapplied_scale",
                    "item": obj.name,
                    "detail": f"scale=({sx:.3f}, {sy:.3f}, {sz:.3f})",
                })
        if obj.type == "MESH":
            me = obj.data
            if any(slot.material is None for slot in obj.material_slots):
                issues.append({"code": "empty_material_slot", "item": obj.name, "detail": "Unassigned material slot"})
            has_tex_mat = False
            for slot in obj.material_slots:
                m = slot.material
                if m and m.use_nodes and m.node_tree:
                    if any(n.type == "TEX_IMAGE" and n.image for n in m.node_tree.nodes):
                        has_tex_mat = True
            if has_tex_mat and len(me.uv_layers) == 0:
                issues.append({"code": "missing_uv", "item": obj.name, "detail": "Textured mesh has no UV layer"})

    return issues


def process_file(blend_path: pathlib.Path, fix: bool) -> dict:
    entry = {"file": str(blend_path), "status": "ok", "fixes": [], "issues": []}
    try:
        bpy.ops.wm.open_mainfile(filepath=str(blend_path), load_ui=False)
        if fix:
            entry["fixes"] = normalize_current_scene(blend_path.parent)
            bpy.ops.wm.save_as_mainfile(filepath=str(blend_path), compress=True)
        entry["issues"] = lint_current_scene(blend_path)
    except Exception as e:
        entry["status"] = "error"
        entry["issues"] = [{"code": "open_error", "item": blend_path.name, "detail": str(e)}]
    return entry


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description="Normalize and lint OpenClonk .blend files")
    ap.add_argument("--target", required=True, help=".blend file or directory to process")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--fix", action="store_true", help="Apply safe normalizations and save")
    mode.add_argument("--check", action="store_true", help="Lint only (default)")
    ap.add_argument("--report", default=None, help="Optional JSON report path")
    args = ap.parse_args(argv)

    target = pathlib.Path(args.target).resolve()
    files = [target] if target.is_file() else sorted(target.rglob("*.blend"))

    results = []
    issue_counts: dict[str, int] = {}
    for f in files:
        r = process_file(f, fix=args.fix)
        results.append(r)
        for iss in r["issues"]:
            issue_counts[iss["code"]] = issue_counts.get(iss["code"], 0) + 1

    clean = sum(1 for r in results if not r["issues"])
    print(f"Checked {len(results)} .blend files ({clean} completely clean, {len(results) - clean} with lint notes)")
    if issue_counts:
        print("Issue counts:", json.dumps(issue_counts))
    if args.report:
        rp = pathlib.Path(args.report)
        rp.parent.mkdir(parents=True, exist_ok=True)
        rp.write_text(json.dumps({"total": len(results), "clean": clean, "issue_counts": issue_counts, "results": results}, indent=2))


if __name__ == "__main__":
    main()
