#!/usr/bin/env python3
"""Prepare a git worktree for fast OpenClonk builds across Linux, macOS, and Windows.

Intended as a T3 Code `runOnWorktreeCreate` script (and safe to run manually):
1. Scopes ccache cross-worktree settings (`base_dir`, `hash_dir=false`) to this build
   via CMake's compiler launcher list (never mutates global `~/.config/ccache/ccache.conf`).
2. Reuses `<main-repo>/build/_deps/*-src` via `FETCHCONTENT_SOURCE_DIR_*` when present
   (no copying, works on all CMake versions).
3. Configures `build/` with Ninja (when available) and `ENABLE_LTO=OFF` for fast dev links.
4. Links `build/planet` -> `../planet` so `openclonk` / `openclonk-server` find `System.ocg`.
"""
from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


def git_path(cwd: Path, *args: str) -> Path | None:
    res = subprocess.run(
        ["git", *args],
        cwd=cwd,
        capture_output=True,
        text=True,
    )
    if res.returncode != 0:
        return None
    raw = res.stdout.strip()
    if not raw:
        return None
    p = Path(raw)
    return p if p.is_absolute() else (cwd / p).resolve()


def ccache_supports_inline_config(ccache: str) -> bool:
    res = subprocess.run([ccache, "--version"], capture_output=True, text=True)
    if res.returncode != 0:
        return False
    m = re.search(r"(\d+)\.(\d+)", res.stdout)
    return bool(m and (int(m.group(1)), int(m.group(2))) >= (4, 8))


def build_cache_launcher(worktree: Path, main_repo: Path | None) -> tuple[str | None, str]:
    """Return (CMake launcher list string or None, human-readable status)."""
    ccache = shutil.which("ccache")
    if ccache:
        if ccache_supports_inline_config(ccache):
            common = worktree.parent
            if main_repo:
                try:
                    common = Path(os.path.commonpath([str(worktree), str(main_repo)]))
                except ValueError:
                    common = worktree.parent
            # Avoid `/` or a drive root: relativizing system include paths across
            # different worktree depths causes cache misses.
            launcher = [
                ccache,
                f"base_dir={common}",
                "hash_dir=false",
                "sloppiness=pch_defines,time_macros,include_file_mtime,include_file_ctime",
            ]
            return ";".join(launcher), f"ccache (base_dir={common})"
        return ccache, f"ccache ({ccache}; upgrade to >=4.8 for scoped cross-worktree base_dir)"

    sccache = shutil.which("sccache")
    if sccache:
        return sccache, f"sccache ({sccache}; note: cross-worktree hits require SCCACHE_BASEDIRS)"

    return None, ""


def find_reusable_fetchcontent_dirs(main_repo: Path | None, worktree: Path) -> list[str]:
    if not main_repo or main_repo == worktree:
        return []
    deps_dir = main_repo / "build" / "_deps"
    if not deps_dir.is_dir():
        return []
    args: list[str] = []
    for entry in sorted(deps_dir.iterdir()):
        if entry.is_dir() and entry.name.endswith("-src"):
            dep_name = entry.name[:-4].upper().replace("-", "_")
            args.append(f"-DFETCHCONTENT_SOURCE_DIR_{dep_name}={entry}")
    return args


def link_planet(worktree: Path, build_dir: Path) -> None:
    planet_src = worktree / "planet"
    planet_dst = build_dir / "planet"
    if not planet_src.is_dir():
        return
    if planet_dst.is_symlink() and not planet_dst.exists():
        planet_dst.unlink()
    if planet_dst.exists() or planet_dst.is_symlink():
        return
    if os.name == "nt":
        # Junctions work on Windows without Developer Mode.
        res = subprocess.run(
            ["cmd", "/c", "mklink", "/J", str(planet_dst), str(planet_src)],
            capture_output=True,
            text=True,
        )
        if res.returncode == 0:
            print(f"[worktree_setup] junctioned {planet_dst} -> {planet_src}")
        else:
            print(f"[worktree_setup] could not create junction {planet_dst}: {res.stderr.strip()}")
        return
    try:
        os.symlink("../planet", planet_dst)
        print(f"[worktree_setup] linked {planet_dst} -> ../planet")
    except OSError as exc:
        print(f"[worktree_setup] could not symlink {planet_dst}: {exc}")


def main() -> int:
    cwd = Path.cwd().resolve()
    worktree = git_path(cwd, "rev-parse", "--show-toplevel") or cwd
    common_dir = git_path(worktree, "rev-parse", "--git-common-dir")
    main_repo = common_dir.parent if common_dir and common_dir.name == ".git" else None

    build_dir = worktree / "build"
    cmake = shutil.which("cmake")
    if not cmake:
        print("[worktree_setup] cmake not found on PATH; skipping configure", file=sys.stderr)
        return 0

    if os.name == "nt" and not (os.environ.get("VSCMD_VER") or os.environ.get("VCPKG_ROOT")):
        print(
            "[worktree_setup] Windows detected without VSCMD_VER/VCPKG_ROOT; "
            "run from a VS Developer shell or pass your vcpkg toolchain manually."
        )
        return 0

    has_ninja = shutil.which("ninja") is not None
    configured = (build_dir / "build.ninja").is_file() or (build_dir / "Makefile").is_file()
    if not configured:
        cmd = [
            cmake,
            "-S",
            str(worktree),
            "-B",
            str(build_dir),
            "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
            "-DENABLE_LTO=OFF",
        ]
        if has_ninja:
            cmd += ["-G", "Ninja"]
        if os.name == "nt":
            vcpkg_root = os.environ.get("VCPKG_ROOT")
            if vcpkg_root:
                toolchain = Path(vcpkg_root) / "scripts" / "buildsystems" / "vcpkg.cmake"
                if toolchain.is_file():
                    cmd += [f"-DCMAKE_TOOLCHAIN_FILE={toolchain}"]
        elif has_ninja:
            launcher, note = build_cache_launcher(worktree, main_repo)
            if launcher:
                print(f"[worktree_setup] compiler cache: {note}")
                cmd += [
                    f"-DCMAKE_C_COMPILER_LAUNCHER={launcher}",
                    f"-DCMAKE_CXX_COMPILER_LAUNCHER={launcher}",
                ]
            else:
                hint = (
                    "install ccache via your package manager"
                    if sys.platform.startswith("linux")
                    else "brew install ccache"
                )
                print(f"[worktree_setup] note: ccache/sccache not found ({hint})")

        fc_args = find_reusable_fetchcontent_dirs(main_repo, worktree)
        if fc_args:
            print(f"[worktree_setup] reusing FetchContent sources: {', '.join(fc_args)}")
            cmd += fc_args

        print("[worktree_setup] configuring:", " ".join(cmd))
        res = subprocess.run(cmd, cwd=worktree)
        if res.returncode != 0:
            cache_file = build_dir / "CMakeCache.txt"
            if cache_file.is_file():
                cache_file.unlink()
            print("[worktree_setup] cmake configure failed", file=sys.stderr)
            return res.returncode
    else:
        print(f"[worktree_setup] {build_dir} already configured")

    link_planet(worktree, build_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
