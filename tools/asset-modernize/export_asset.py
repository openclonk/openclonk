#!/usr/bin/env python3
"""One-command OpenClonk asset exporter: .blend -> .glb -> Ogre .mesh + .skeleton.

Leaves existing Scene.material untouched (preserving player-color overlays,
scrolling textures, and custom shader passes).

Usage:
  python3 tools/asset-modernize/export_asset.py path/to/model.blend \
    --out-dir path/to/Object.ocd \
    --skeleton-name WoodenCabin.skeleton
"""
from __future__ import annotations

import argparse
import json
import pathlib
import shutil
import subprocess
import tempfile
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import glb_to_ogre


def find_blender(explicit: str | None) -> str:
    if explicit:
        return explicit
    for cand in (
        shutil.which("blender"),
        "/Applications/Blender.app/Contents/MacOS/Blender",
        "/usr/bin/blender",
        "/snap/bin/blender",
        r"C:\Program Files\Blender Foundation\Blender 5.0\blender.exe",
        r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe",
    ):
        if cand and pathlib.Path(cand).is_file():
            return cand
    raise FileNotFoundError("Blender not found; pass --blender /path/to/Blender")


def main():
    ap = argparse.ArgumentParser(description="Export modern .blend to OpenClonk .mesh + .skeleton via glTF 2.0")
    ap.add_argument("blend", help="Modern .blend file (Blender 4.5+)")
    ap.add_argument("--out-dir", required=True, help="Target .ocd directory")
    ap.add_argument("--mesh-name", default="Graphics.mesh", help="Output mesh filename (default: Graphics.mesh)")
    ap.add_argument("--skeleton-name", default=None, help="Output skeleton filename (e.g. WoodenCabin.skeleton)")
    ap.add_argument("--keep-glb", default=None, help="Optional path to keep intermediate .glb")
    ap.add_argument("--blender", default=None, help="Path to Blender executable")
    args = ap.parse_args()

    blend_path = pathlib.Path(args.blend).resolve()
    out_dir = pathlib.Path(args.out_dir).resolve()
    blender = find_blender(args.blender)

    with tempfile.TemporaryDirectory() as tmp:
        glb_path = pathlib.Path(args.keep_glb).resolve() if args.keep_glb else pathlib.Path(tmp) / (blend_path.stem + ".glb")
        glb_path.parent.mkdir(parents=True, exist_ok=True)
        py_expr = (
            "import bpy;"
            f"bpy.ops.export_scene.gltf("
            f"filepath={str(glb_path)!r},"
            "export_format='GLB',"
            "export_yup=True,"
            "export_animations=True,"
            "export_animation_mode='ACTIONS',"
            "export_apply=False)"
        )
        proc = subprocess.run(
            [blender, "--background", "--factory-startup", str(blend_path), "--python-expr", py_expr],
            capture_output=True,
            text=True,
        )
        if proc.returncode != 0 or not glb_path.is_file():
            print(proc.stdout)
            print(proc.stderr)
            raise RuntimeError(f"Blender glTF export failed (exit {proc.returncode})")

        skel_name = args.skeleton_name or f"{out_dir.stem}.skeleton"
        skel_out = out_dir / skel_name
        res = glb_to_ogre.convert_glb_to_ogre(
            glb_path,
            out_dir / args.mesh_name,
            skel_out,
        )
        # Remove stale skeleton if the newly exported mesh is unskinned
        if res["skeleton"] is None and skel_out.is_file():
            skel_out.unlink()
        print(json.dumps(res, indent=2))


if __name__ == "__main__":
    main()
