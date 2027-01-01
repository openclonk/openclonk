import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import pack_assets


def write_pack(file, entries):
    with zipfile.ZipFile(file, "w", zipfile.ZIP_DEFLATED) as pack:
        for name, content in entries.items():
            pack.writestr(zipfile.ZipInfo(name), content)


class PackAssetsTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def test_validates_case_and_nested_entries(self):
        pack = self.root / "Example.ocf"
        write_pack(pack, {"Scenario.ocs/Scenario.txt": b"[Head]", "Scenario.ocs/Empty.txt": b""})
        size, digest = pack_assets.check_pack(pack, ["Scenario.ocs/Scenario.txt"])
        self.assertEqual(size, pack.stat().st_size)
        self.assertRegex(digest, "^[a-f0-9]{64}$")
        with self.assertRaisesRegex(ValueError, "Missing required file"):
            pack_assets.check_pack(pack, ["Scenario.ocs/scenario.txt"])
        with self.assertRaisesRegex(ValueError, "Missing required file"):
            pack_assets.check_pack(pack, ["Missing.ocs/Scenario.txt"])
        with self.assertRaisesRegex(ValueError, "Missing required file"):
            pack_assets.check_pack(pack, ["Scenario.ocs/Empty.txt"])
        pack.write_bytes(pack.read_bytes()[:-4])
        with self.assertRaisesRegex(ValueError, "Truncated"):
            pack_assets.check_pack(pack, [])
        with zipfile.ZipFile(pack, "w") as stored:
            stored.writestr("Scenario.txt", b"[Head]")
        pack.write_bytes(pack.read_bytes().replace(b"[Head]", b"[Dead]"))
        with self.assertRaisesRegex(ValueError, "Damaged entry Scenario.txt"):
            pack_assets.check_pack(pack, [])

    @patch("pack_assets.subprocess.run")
    def test_zero_exit_does_not_hide_a_failed_pack(self, run):
        source = self.root / "System.ocg"
        source.mkdir()
        run.return_value = subprocess.CompletedProcess([], 0, "", "Pack failed")
        with self.assertRaisesRegex(ValueError, "(?s)did not produce a valid System.ocg.*Pack failed"):
            pack_assets.pack_group(self.root / "c4group", source, self.root / "out", self.root, [])

    @patch("pack_assets.subprocess.run")
    def test_staging_publishes_complete_releases_and_preserves_previous_manifest(self, run):
        planet = self.root / "planet"
        planet.mkdir()
        groups = {**pack_assets.GROUPS, pack_assets.MUSIC_GROUP: pack_assets.MUSIC_ENTRIES}
        for name in groups:
            (planet / name).mkdir()
        output = self.root / "web"
        bad_group = None

        def run_tool(command, **kwargs):
            _, source, option, destination = command
            self.assertEqual(option, "-tz")
            name = Path(source).name
            if name != bad_group:
                write_pack(Path(destination), {entry: entry.encode("ascii") for entry in groups[name]})
            return subprocess.CompletedProcess(command, 0, "", "")

        run.side_effect = run_tool
        tool = self.root / "c4group"
        manifest = pack_assets.stage_release(planet, tool, output)
        manifest_path = output / pack_assets.MANIFEST_NAME
        self.assertEqual(json.loads(manifest_path.read_text(encoding="utf-8")), manifest)
        self.assertEqual(len(manifest["entries"]), 7)
        self.assertEqual(
            {path.name for path in (output / "assets" / manifest["buildId"]).iterdir()},
            set(pack_assets.GROUPS),
        )
        for name in pack_assets.SHELL_FILES:
            self.assertTrue((output / name).is_file())

        self.assertEqual(pack_assets.stage_release(planet, tool, output), manifest)
        bad_group = "Tutorials.ocf"
        with self.assertRaisesRegex(ValueError, "did not produce a valid Tutorials.ocf"):
            pack_assets.stage_release(planet, tool, output, include_music=True)
        self.assertEqual(json.loads(manifest_path.read_text(encoding="utf-8")), manifest)

        bad_group = None
        music = pack_assets.stage_release(planet, tool, output, include_music=True)
        self.assertNotEqual(music["buildId"], manifest["buildId"])
        self.assertEqual(len(music["entries"]), 8)
        self.assertFalse(music["entries"][-1]["required"])


if __name__ == "__main__":
    unittest.main()
