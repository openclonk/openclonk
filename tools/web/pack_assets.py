"""Pack OpenClonk Web data with the host c4group and stage the static shell."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile
import zlib


MANIFEST_NAME = "asset-manifest.json"
SHELL_FILES = ("index.html", "style.css", "shell.mjs", "assets.mjs", "profiles.mjs", "storage.mjs")
GROUPS = {
    "System.ocg": ("Functions.c", "LanguageUS.txt", "PlayerControls.txt"),
    "Graphics.ocg": ("Endeavour.ttf", "Clouds1.jpg", "Clouds2.jpg"),
    "Material.ocg": ("TEXMAP.TXT", "Earth.ocm"),
    "Objects.ocd": ("Clonk.ocd/DefCore.txt", "Clonk.ocd/Graphics.mesh"),
    "Decoration.ocd": ("System.ocg/Scorches.c",),
    "Sound.ocg": ("Liquids.ocg/Splash1.wav",),
    "Tutorials.ocf": ("Tutorial01.ocs/Scenario.txt", "Tutorial.ocd/TutorialGoal.ocd/DefCore.txt"),
}
MUSIC_GROUP = "Music.ocg"
MUSIC_ENTRIES = ("Cavern.ogg",)
MAX_GROUP_BYTES = 128 * 1024**2
MAX_ASSET_BYTES = 256 * 1024**2


def check_pack(path, required_entries):
    if not path.is_file() or not 0 < path.stat().st_size <= MAX_GROUP_BYTES:
        raise ValueError(f"Missing, empty or oversized pack: {path.name}")
    try:
        with zipfile.ZipFile(path) as pack:
            sizes = {entry.filename: entry.file_size for entry in pack.infolist()}
            if sum(sizes.values()) > MAX_ASSET_BYTES:
                raise ValueError(f"{path.name}: Oversized pack contents")
            damaged = pack.testzip()
    except (zipfile.BadZipFile, zlib.error, EOFError) as error:
        raise ValueError(f"{path.name}: Truncated or invalid ZIP archive: {error}") from error
    if damaged:
        raise ValueError(f"{path.name}: Damaged entry {damaged}")
    for required in required_entries:
        if not sizes.get(required):
            raise ValueError(f"{path.name}: Missing required file {required}")
    packed = path.read_bytes()
    return len(packed), hashlib.sha256(packed).hexdigest()


def pack_group(tool, source, destination, work_dir, required_entries):
    if not source.is_dir():
        raise ValueError(f"Missing source group directory: {source}")
    result = subprocess.run(
        [str(tool), str(source), "-tz", str(destination)],
        cwd=work_dir, capture_output=True, text=True, errors="replace", check=False,
    )
    details = (result.stderr.strip() or result.stdout.strip())[-2000:]
    if result.returncode:
        raise ValueError(f"c4group exited with code {result.returncode} for {source.name}: {details}")
    try:
        return check_pack(destination, required_entries)
    except ValueError as error:
        raise ValueError(f"c4group did not produce a valid {source.name}: {error}\n{details}") from error


def build_manifest(entries):
    index = "".join(
        f"{entry['path']}\t{entry['size']}\t{entry['sha256']}\t{int(entry['required'])}\n"
        for entry in sorted(entries, key=lambda entry: entry["path"])
    )
    return {
        "version": 1,
        "buildId": hashlib.sha256(index.encode("ascii")).hexdigest(),
        "entries": entries,
    }


def stage_release(planet, tool, output, include_music=False):
    if output.is_relative_to(planet):
        raise ValueError("The staging directory must be outside planet")
    source_groups = {path.name: path for path in planet.iterdir()}
    groups = dict(GROUPS)
    if include_music:
        groups[MUSIC_GROUP] = MUSIC_ENTRIES
    missing = groups.keys() - source_groups.keys()
    if missing:
        raise ValueError(f"Missing case-exact groups in {planet}: {', '.join(sorted(missing))}")
    assets = output / "assets"
    assets.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".web-stage-", dir=output) as work:
        work = Path(work)
        packs = work / "packs"
        packs.mkdir()
        entries = []
        for name, required_entries in groups.items():
            size, digest = pack_group(tool, source_groups[name], packs / name, work, required_entries)
            entries.append({"path": name, "size": size, "sha256": digest, "required": name != MUSIC_GROUP})
        if sum(entry["size"] for entry in entries) > MAX_ASSET_BYTES:
            raise ValueError("Packed release exceeds the browser asset size limit")
        manifest = build_manifest(entries)
        (work / MANIFEST_NAME).write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        for name in SHELL_FILES:
            shutil.copyfile(Path(__file__).with_name(name), work / name)

        release = assets / manifest["buildId"]
        try:
            packs.rename(release)
        except OSError:
            if not release.is_dir():
                raise
            # A repeat build can reuse the immutable path only if its bytes agree.
            for entry in entries:
                path = release / entry["path"]
                if (not path.is_file() or path.stat().st_size != entry["size"] or
                        hashlib.sha256(path.read_bytes()).hexdigest() != entry["sha256"]):
                    raise ValueError(f"Existing staged release differs at {path}")
        for name in SHELL_FILES:
            (work / name).replace(output / name)
        (work / MANIFEST_NAME).replace(output / MANIFEST_NAME)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--planet", type=Path, required=True, help="OpenClonk planet source directory")
    parser.add_argument("--c4group", type=Path, required=True, help="Host c4group executable")
    parser.add_argument("--output", type=Path, required=True, help="Web distribution root")
    parser.add_argument("--include-music", action="store_true", help="Pack Music.ocg as an optional asset")
    args = parser.parse_args()
    try:
        manifest = stage_release(
            args.planet.resolve(), args.c4group.resolve(strict=True), args.output.resolve(), args.include_music,
        )
    except (OSError, ValueError) as error:
        parser.exit(1, f"pack_assets: {error}\n")
    print(f"Staged {len(manifest['entries'])} groups in release {manifest['buildId']}")


if __name__ == "__main__":
    main()
