import hashlib
import json
from pathlib import Path
import tarfile
import tempfile
import unittest

from deploy_tonky import MODULES, package_release
from pack_assets import GROUPS, build_manifest


class TonkyPackageTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.dist = self.root / "web"
        self.dist.mkdir()
        entries = [
            dict(path=name, size=len(name), sha256=hashlib.sha256(name.encode()).hexdigest(), required=True)
            for name in GROUPS
        ]
        manifest = build_manifest(entries)
        self.asset_dir = self.dist / "assets" / manifest["buildId"]
        self.asset_dir.mkdir(parents=True)
        for name in GROUPS:
            (self.asset_dir / name).write_bytes(name.encode())
        (self.dist / "asset-manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        (self.dist / "index.html").write_text(
            '<head><script type="module" src="./shell.mjs"></script></head>', encoding="utf-8"
        )
        (self.dist / "style.css").write_bytes(b"body{}")
        (self.dist / "openclonk.wasm").write_bytes(b"\0asm")
        for name in MODULES:
            (self.dist / f"{name}.mjs").write_text('import "./assets.mjs";', encoding="utf-8")
        (self.dist / "Player.ocp").write_bytes(b"test fixture outside the release allowlist")

    def test_packages_versioned_shell_and_only_current_packs(self):
        archive = self.root / "release.tgz"
        release, files = package_release(self.dist, archive)
        with tarfile.open(archive) as bundle:
            index = bundle.extractfile("index.html").read().decode("utf-8")
            self.assertIn(f'<base href="./releases/{release}/"', index)
            self.assertIn('cache: "no-store"', index)
            self.assertIn('new URL("shell.js", document.baseURI)', index)
            self.assertNotIn('src="./shell.js"', index)
            self.assertIn('src="./shell.js"', bundle.extractfile("release/index.html").read().decode("utf-8"))
            self.assertIn('import "./assets.js"', bundle.extractfile("release/shell.js").read().decode("utf-8"))
            self.assertNotIn("release/Player.ocp", bundle.getnames())
            self.assertEqual(len(files), len(GROUPS) + 9)
            for name, (digest, size) in files.items():
                content = bundle.extractfile("release/" + name).read()
                self.assertEqual(len(content), size)
                self.assertEqual(hashlib.sha256(content).hexdigest(), digest)
        self.assertEqual(package_release(self.dist, archive)[0], release)
        (self.dist / "openclonk.wasm").write_bytes(b"\0asm changed")
        self.assertNotEqual(package_release(self.dist, archive)[0], release)

    def test_rejects_mismatched_pack(self):
        (self.asset_dir / "System.ocg").write_bytes(b"x" * len("System.ocg"))
        with self.assertRaisesRegex(ValueError, "verification"):
            package_release(self.dist, self.root / "release.tgz")


if __name__ == "__main__":
    unittest.main()
