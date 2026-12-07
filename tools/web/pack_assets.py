"""Pack OpenClonk Web data with the host c4group and stage the static shell."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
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
    "Experimental.ocf": ("Title.txt",),
    "Tutorials.ocf": ("Tutorial01.ocs/Scenario.txt", "Tutorial.ocd/TutorialGoal.ocd/DefCore.txt"),
}
SLIME_WORLD_ENTRIES = (
    "SlimeWorld.ocs/Scenario.txt",
    "SlimeWorld.ocs/Map.c",
    "SlimeWorld.ocs/Material.ocg/TexMap.txt",
    "SlimeWorld.ocs/Sound.ocg/Slime.ocg/SlimeBounce24.wav",
)
MUSIC_GROUP = "Music.ocg"
MUSIC_ENTRIES = ("Cavern.ogg",)
GZIP_MAGIC = b"\x1f\x8b"
C4GROUP_MAGIC = b"\x1e\x8c"
C4GROUP_ID = b"RedWolf Design GrpFolder\0"
HEADER_SIZE = 204
ENTRY_SIZE = 316
MAX_GROUP_BYTES = 128 * 1024**2
MAX_ASSET_BYTES = 256 * 1024**2


def read_group(data, start, end):
    if end - start < HEADER_SIZE:
        raise ValueError("Truncated C4Group header")
    header = bytearray(byte ^ 237 for byte in data[start:start + HEADER_SIZE])
    for index in range(0, len(header), 3):
        header[index], header[index + 2] = header[index + 2], header[index]
    version, minor, count = struct.unpack_from("<iii", header, 28)
    if not header.startswith(C4GROUP_ID) or version != 1 or not 0 <= minor <= 2 or count < 0:
        raise ValueError("Invalid C4Group header")
    offset = start + HEADER_SIZE + count * ENTRY_SIZE
    if offset > end:
        raise ValueError("Truncated C4Group directory")
    entries = {}
    for index in range(start + HEADER_SIZE, offset, ENTRY_SIZE):
        name = data[index:index + 260].split(b"\0", 1)[0]
        child, size = struct.unpack_from("<ii", data, index + 264)
        if not name or len(name) == 260 or name in entries or size < 0 or offset + size > end:
            raise ValueError("Invalid C4Group entry")
        entries[name] = (offset, offset + size, bool(child))
        offset += size
    if offset != end:
        raise ValueError("Unexpected bytes after C4Group entries")
    return entries


def check_pack(path, required_entries):
    if not path.is_file() or not 0 < path.stat().st_size <= MAX_GROUP_BYTES:
        raise ValueError(f"Missing, empty or oversized pack: {path.name}")
    packed = path.read_bytes()
    if packed[:2] not in (C4GROUP_MAGIC, GZIP_MAGIC):
        raise ValueError(f"{path.name}: Invalid C4Group compression header")
    inflator = zlib.decompressobj(zlib.MAX_WBITS + 16)
    unpacked = inflator.decompress(GZIP_MAGIC + packed[2:], MAX_ASSET_BYTES + 1)
    if not inflator.eof or inflator.unused_data or len(unpacked) > MAX_ASSET_BYTES:
        raise ValueError(f"{path.name}: Truncated, oversized or invalid C4Group stream")
    root = read_group(unpacked, 0, len(unpacked))
    for required in required_entries:
        entries = root
        parts = required.encode("ascii").split(b"/")
        for part in parts[:-1]:
            start, end, child = entries.get(part, (0, 0, False))
            if not child:
                raise ValueError(f"{path.name}: Missing required child group in {required}")
            entries = read_group(unpacked, start, end)
        start, end, child = entries.get(parts[-1], (0, 0, False))
        if child or end <= start:
            raise ValueError(f"{path.name}: Missing required file {required}")
    return len(packed), hashlib.sha256(packed).hexdigest()


def pack_group(tool, source, destination, work_dir, required_entries):
    if not source.is_dir():
        raise ValueError(f"Missing source group directory: {source}")
    result = subprocess.run(
        [str(tool), str(source), "-t", str(destination)],
        cwd=work_dir, capture_output=True, text=True, errors="replace", check=False,
    )
    details = (result.stderr.strip() or result.stdout.strip())[-2000:]
    if result.returncode:
        raise ValueError(f"c4group exited with code {result.returncode} for {source.name}: {details}")
    try:
        return check_pack(destination, required_entries)
    except (ValueError, zlib.error) as error:
        raise ValueError(f"c4group did not produce a valid {source.name}: {error}\n{details}") from error


def build_manifest(entries, scenarios=None):
    index = "".join(
        f"{entry['path']}\t{entry['size']}\t{entry['sha256']}\t{int(entry['required'])}\n"
        for entry in sorted(entries, key=lambda entry: entry["path"])
    )
    manifest = {
        "version": 1,
        "buildId": hashlib.sha256(index.encode("ascii")).hexdigest(),
        "entries": entries,
    }
    if scenarios is not None:
        manifest["scenarios"] = list(scenarios)
    return manifest


def stage_release(planet, tool, output, include_music=False, scenarios=None):
    if output.is_relative_to(planet):
        raise ValueError("The staging directory must be outside planet")
    source_groups = {path.name: path for path in planet.iterdir()}
    groups = dict(GROUPS)
    has_slime_world = scenarios is not None or (planet / "Experimental.ocf" / "SlimeWorld.ocs").is_dir()
    if has_slime_world:
        groups["Experimental.ocf"] = SLIME_WORLD_ENTRIES
    if include_music:
        groups[MUSIC_GROUP] = MUSIC_ENTRIES
    missing = groups.keys() - source_groups.keys()
    if missing:
        raise ValueError(f"Missing case-exact groups in {planet}: {', '.join(sorted(missing))}")
    assets = output / "assets"
    assets.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".web-stage-", dir=output) as work:
        work = Path(work)
        if scenarios is not None:
            extras = work / "Experimental.ocf"
            shutil.copytree(source_groups["Experimental.ocf"], extras, ignore=shutil.ignore_patterns("SlimeWorld.ocs"))
            shutil.copytree(scenarios / "SlimeWorld.ocs", extras / "SlimeWorld.ocs")
            source_groups[extras.name] = extras
        packs = work / "packs"
        packs.mkdir()
        entries = []
        for name, required_entries in groups.items():
            size, digest = pack_group(tool, source_groups[name], packs / name, work, required_entries)
            entries.append({"path": name, "size": size, "sha256": digest, "required": name != MUSIC_GROUP})
        if sum(entry["size"] for entry in entries) > MAX_ASSET_BYTES:
            raise ValueError("Packed release exceeds the browser asset size limit")
        available_scenarios = ["Tutorials.ocf/Tutorial01.ocs"]
        if has_slime_world:
            available_scenarios.append("Experimental.ocf/SlimeWorld.ocs")
        manifest = build_manifest(entries, available_scenarios)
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
    parser.add_argument("--scenarios", type=Path, help="Standalone OpenClonk scenarios checkout")
    parser.add_argument("--include-music", action="store_true", help="Pack Music.ocg as an optional asset")
    args = parser.parse_args()
    try:
        manifest = stage_release(
            args.planet.resolve(), args.c4group.resolve(strict=True), args.output.resolve(), args.include_music,
            args.scenarios.resolve(strict=True) if args.scenarios else None,
        )
    except (OSError, ValueError) as error:
        parser.exit(1, f"pack_assets: {error}\n")
    print(f"Staged {len(manifest['entries'])} groups in release {manifest['buildId']}")


if __name__ == "__main__":
    main()
