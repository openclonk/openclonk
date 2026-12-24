#!/usr/bin/env python3
"""Check two c4group builds against the same reproducible archive fixture."""

import argparse
import gzip
from pathlib import Path
import random
import shutil
import subprocess
import tempfile


def run(tool, path, command):
    subprocess.run([tool, path, command], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    rng = random.Random(81)
    entries = {
        "Scenario.txt": b"[Head]\nTitle=Archive compatibility\nVersion=8,1\n",
        "Script.c": b"func Initialize() {}\n" * 10000,
        "Payload.bin": bytes(rng.randrange(256) for _ in range(131073)),
        "Empty.txt": b"",
    }
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        archive = root / "Fixture.ocs"
        archive.mkdir()
        for name, data in entries.items():
            (archive / name).write_bytes(data)
        packed = []
        for writer, reader in [(args.reference, args.candidate),
                               (args.candidate, args.reference)]:
            run(writer, archive, "-p")
            data = archive.read_bytes()
            if data[:2] != b"\x1e\x8c":
                raise ValueError("unexpected group signature")
            packed.append(data)
            standard = root / "Standard.ocs"
            standard.write_bytes(b"\x1f\x8b" + data[2:])
            gzip.decompress(standard.read_bytes())  # Also check CRC and length.
            for path in (archive, standard):
                run(reader, path, "-u")
                if {p.name: p.read_bytes() for p in path.iterdir()} != entries:
                    raise ValueError(f"{reader} did not recover the original entries")
            shutil.rmtree(standard)
        if packed[0] != packed[1]:
            raise ValueError("compressed group bytes differ")
        print("Identical group bytes and successful cross-version reads in both directions.")


if __name__ == "__main__":
    main()
