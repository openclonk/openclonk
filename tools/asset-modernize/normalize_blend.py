#!/usr/bin/env python3
"""Normalize and lint modern OpenClonk .blend files.

Normalization rules (applied with --fix, audited with --check):
  1. No packed/bundled textures: unpack external images alongside the .blend
     (comparing SHA-256 bytes so differing files never collide/overwrite) and
     convert all paths to relative (//filename.ext).
  2. Preserve animations: mark all non-empty Actions with use_fake_user=True
     (supporting both Blender 4.x Action.fcurves and Blender 5.0 Slotted Actions).
  3. Clean orphans: purge unused orphan data-blocks via bpy.data.orphans_purge.
  4. Lint checks (reported, non-destructive; --check exits non-zero if any fail):
     - missing_texture: image filepath does not exist on disk
     - packed_image: image is still packed inside the .blend
     - absolute_path: image filepath is not relative (//...)
     - name_collision: packed image collided with a differing file on disk
     - unapplied_scale: mesh or armature object has scale != (1, 1, 1)
     - missing_uv: mesh has a textured material but no UV layer
     - empty_material_slot: mesh has an unassigned None material slot
     - legacy_material: material has no node tree or no Material Output node

Usage:
  /path/to/Blender --background --factory-startup \
    --python tools/asset-modernize/normalize_blend.py -- \
    --target /path/to/models [--fix | --check] [--report report.json]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import re
import sys
import bpy


def count_action_fcurves(act: bpy.types.Action) -> int:
    """Count F-Curves across both Blender 4.x and Blender 5.0+ Slotted Actions."""
    if hasattr(act, "fcurves"):
        return len(act.fcurves)
    total = 0
    for layer in getattr(act, "layers", ()):
        for strip in getattr(layer, "strips", ()):
            for cbag in getattr(strip, "channelbags", ()):
                total += len(getattr(cbag, "fcurves", ()))
    return total


def _safe_filename(img: bpy.types.Image) -> str:
    raw = img.filepath.replace("\\", "/") if img.filepath else ""
    name = pathlib.Path(raw).name if raw else ""
    if not name or name in (".", ".."):
        name = img.name
    # Strip any path separators, drive colons, or traversal sequences
    name = re.sub(r"[\\/:*?\"<>|]+", "_", name).strip(". ")
    if not name:
        name = "texture"
    if "." not in name:
        # Detect image format from packed magic bytes if available
        ext = ".png"
        if img.packed_file is not None:
            head = img.packed_file.data[:4]
            if head[:2] == b"\xff\xd8":
                ext = ".jpg"
            elif head[:2] == b"BM":
                ext = ".bmp"
        name += ext
    return name


def _unique_unpack_path(blend_dir: pathlib.Path, fname: str, payload: bytes) -> tuple[pathlib.Path, bool, bool]:
    """Return (target_path, should_write, collided) without overwriting differing files."""
    blend_dir_resolved = blend_dir.resolve()
    cand = (blend_dir / fname).resolve()
    if cand.parent != blend_dir_resolved:
        raise ValueError(f"Refusing to unpack outside blend directory: {fname!r}")

    payload_hash = hashlib.sha256(payload).hexdigest()
    if not cand.exists():
        return cand, True, False
    if hashlib.sha256(cand.read_bytes()).hexdigest() == payload_hash:
        return cand, False, False

    # Different file already exists with this name -> pick unique suffixed filename
    stem = cand.stem
    suffix = cand.suffix
    idx = 1
    while True:
        alt = (blend_dir / f"{stem}_{idx}{suffix}").resolve()
        if alt.parent != blend_dir_resolved:
            raise ValueError(f"Invalid collision path: {alt}")
        if not alt.exists():
            return alt, True, True
        if hashlib.sha256(alt.read_bytes()).hexdigest() == payload_hash:
            return alt, False, True
        idx += 1


def normalize_current_scene(blend_dir: pathlib.Path) -> tuple[list[str], list[dict]]:
    """Apply safe automatic normalizations to the currently open Blender file."""
    actions_taken: list[str] = []
    extra_issues: list[dict] = []

    # 1. Preserve all non-empty animation actions before orphan purge
    for act in bpy.data.actions:
        if count_action_fcurves(act) > 0 and not act.use_fake_user:
            act.use_fake_user = True
            actions_taken.append(f"fake_user:{act.name}")

    # 2. Unpack any bundled images to blend_dir (never lose bytes on name collision)
    for img in list(bpy.data.images):
        if img.source != "FILE":
            continue
        if img.packed_file is not None:
            fname = _safe_filename(img)
            payload = bytes(img.packed_file.data)
            out_path, should_write, collided = _unique_unpack_path(blend_dir, fname, payload)
            if should_write:
                out_path.write_bytes(payload)
                actions_taken.append(f"unpacked:{out_path.name}")
            if collided:
                extra_issues.append({
                    "code": "name_collision",
                    "item": img.name,
                    "detail": f"Packed image collided with differing {fname}; unpacked as {out_path.name}",
                })
            img.unpack(method="REMOVE")
            img.filepath = f"//{out_path.name}"
            actions_taken.append(f"unbundled:{out_path.name}")

    # 3. Convert all image paths to relative (//...), preferring local copies in blend_dir
    for img in bpy.data.images:
        if img.source != "FILE" or not img.filepath:
            continue
        raw_fp = img.filepath.replace("\\", "/")
        base = pathlib.Path(raw_fp[2:] if raw_fp.startswith("//") else raw_fp).name
        if base and (blend_dir / base).is_file():
            target_rel = f"//{base}"
            if img.filepath != target_rel:
                img.filepath = target_rel
                actions_taken.append(f"relinked:{base}")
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

    # 4. Purge orphan data-blocks safely via bpy.data.orphans_purge
    try:
        removed = bpy.data.orphans_purge(do_local_ids=True, do_linked_ids=False, do_recursive=True)
        if removed:
            actions_taken.append(f"purged_orphans:{removed}")
    except Exception as e:
        extra_issues.append({"code": "purge_warning", "item": "orphans_purge", "detail": str(e)})

    return actions_taken, extra_issues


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
            rel_part = img.filepath[2:] if img.filepath.startswith("//") else img.filepath
            resolved = (blend_dir / rel_part) if img.filepath.startswith("//") else pathlib.Path(rel_part)
            if not resolved.is_file():
                issues.append({"code": "missing_texture", "item": img.name, "detail": f"File not found: {img.filepath}"})

    # Check materials (avoid deprecated Material.use_nodes in Blender 5.0+)
    for mat in bpy.data.materials:
        if mat.is_grease_pencil or mat.users == 0:
            continue
        nt = getattr(mat, "node_tree", None)
        has_output = nt is not None and any(n.type == "OUTPUT_MATERIAL" for n in nt.nodes)
        if not has_output:
            issues.append({"code": "legacy_material", "item": mat.name, "detail": "Material has no node tree / Material Output"})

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
                nt = getattr(m, "node_tree", None) if m else None
                if nt and any(n.type == "TEX_IMAGE" and n.image for n in nt.nodes):
                    has_tex_mat = True
            if has_tex_mat and len(me.uv_layers) == 0:
                issues.append({"code": "missing_uv", "item": obj.name, "detail": "Textured mesh has no UV layer"})

    return issues


def process_file(blend_path: pathlib.Path, fix: bool) -> dict:
    entry = {"file": str(blend_path), "status": "ok", "fixes": [], "issues": []}
    try:
        bpy.ops.wm.open_mainfile(filepath=str(blend_path), load_ui=False)
        extra_issues: list[dict] = []
        if fix:
            bpy.context.preferences.filepaths.save_version = 0
            entry["fixes"], extra_issues = normalize_current_scene(blend_path.parent)
            bpy.ops.wm.save_as_mainfile(filepath=str(blend_path), compress=True, relative_remap=False)
        entry["issues"] = extra_issues + lint_current_scene(blend_path)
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
    mode.add_argument("--check", action="store_true", help="Lint only (exits non-zero if issues found)")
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
    if args.check and issue_counts:
        sys.exit(1)


if __name__ == "__main__":
    main()
