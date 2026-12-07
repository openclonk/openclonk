import gzip
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import pack_assets


def encode_directory(tree):
    header = struct.pack("<28siii164x", b"RedWolf Design GrpFolder", 1, 2, len(tree))
    scrambled = bytearray(value ^ 0xED for value in header)
    scrambled[::3], scrambled[2::3] = scrambled[2::3], scrambled[::3]
    directory = bytearray()
    payload = bytearray()
    for name, item in tree.items():
        child = isinstance(item, dict)
        data = encode_directory(item) if child else item
        directory += struct.pack("<260siiii40x", name.encode("ascii"), 0, child, len(data), len(payload))
        payload += data
    return scrambled + directory + payload


def write_pack(file, tree):
    file.write_bytes(b"\x1e\x8c" + gzip.compress(encode_directory(tree), mtime=0)[2:])


def required_tree(requirements):
    tree = {}
    for name in requirements:
        parts = name.split("/")
        directory = tree
        for part in parts[:-1]:
            directory = directory.setdefault(part, {})
        directory[parts[-1]] = name.encode("ascii")
    return tree


class PackAssetsTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def test_validates_case_and_child_group_entries(self):
        pack = self.root / "Example.ocf"
        write_pack(pack, {"Scenario.ocs": {"Scenario.txt": b"[Head]"}})
        size, digest = pack_assets.check_pack(pack, ["Scenario.ocs/Scenario.txt"])
        self.assertEqual(size, pack.stat().st_size)
        self.assertRegex(digest, "^[a-f0-9]{64}$")
        with self.assertRaisesRegex(ValueError, "Missing required file"):
            pack_assets.check_pack(pack, ["Scenario.ocs/scenario.txt"])
        with self.assertRaisesRegex(ValueError, "Missing required child"):
            pack_assets.check_pack(pack, ["Missing.ocs/Scenario.txt"])
        pack.write_bytes(pack.read_bytes()[:-4])
        with self.assertRaisesRegex(ValueError, "Truncated"):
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
            self.assertEqual(option, "-t")
            name = Path(source).name
            if name != bad_group:
                write_pack(Path(destination), required_tree(groups[name]))
            return subprocess.CompletedProcess(command, 0, "", "")

        run.side_effect = run_tool
        tool = self.root / "c4group"
        manifest = pack_assets.stage_release(planet, tool, output)
        manifest_path = output / pack_assets.MANIFEST_NAME
        self.assertEqual(json.loads(manifest_path.read_text(encoding="utf-8")), manifest)
        self.assertEqual(len(manifest["entries"]), 8)
        self.assertEqual(manifest["scenarios"], ["Tutorials.ocf/Tutorial01.ocs"])
        self.assertEqual(
            {path.name for path in (output / "assets" / manifest["buildId"]).iterdir()},
            set(pack_assets.GROUPS),
        )
        for name in pack_assets.SHELL_FILES:
            self.assertTrue((output / name).is_file())

        self.assertEqual(pack_assets.stage_release(planet, tool, output), manifest)
        bad_group = "Experimental.ocf"
        with self.assertRaisesRegex(ValueError, "did not produce a valid Experimental.ocf"):
            pack_assets.stage_release(planet, tool, output, include_music=True)
        self.assertEqual(json.loads(manifest_path.read_text(encoding="utf-8")), manifest)

        bad_group = None
        music = pack_assets.stage_release(planet, tool, output, include_music=True)
        self.assertNotEqual(music["buildId"], manifest["buildId"])
        self.assertEqual(len(music["entries"]), 9)
        self.assertFalse(music["entries"][-1]["required"])

    @patch("pack_assets.subprocess.run")
    def test_staging_overlays_optional_slime_world_scenarios(self, run):
        planet = self.root / "planet"
        planet.mkdir()
        for name in pack_assets.GROUPS:
            (planet / name).mkdir()
        scenarios = self.root / "openclonk_scenarios"
        (scenarios / "SlimeWorld.ocs").mkdir(parents=True)
        (scenarios / "SlimeWorld.ocs" / "Scenario.txt").write_text("[Head]\n", encoding="utf-8")
        output = self.root / "web"

        def run_tool(command, **kwargs):
            _, source, _, destination = command
            name = Path(source).name
            required = pack_assets.SLIME_WORLD_ENTRIES if name == "Experimental.ocf" else pack_assets.GROUPS[name]
            write_pack(Path(destination), required_tree(required))
            return subprocess.CompletedProcess(command, 0, "", "")

        run.side_effect = run_tool
        manifest = pack_assets.stage_release(planet, self.root / "c4group", output, scenarios=scenarios)
        self.assertEqual(len(manifest["entries"]), 8)
        self.assertEqual(
            manifest["scenarios"],
            ["Tutorials.ocf/Tutorial01.ocs", "Experimental.ocf/SlimeWorld.ocs"],
        )


if __name__ == "__main__":
    unittest.main()
