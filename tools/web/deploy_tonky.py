#!/usr/bin/env python3
"""Build OpenClonk Web and publish a versioned release to tonky.cc."""

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
from urllib.request import Request, urlopen

from pack_assets import GROUPS, MUSIC_GROUP, build_manifest

SITE = "https://tonky.cc/openclonk/"
WEB_ROOT = "/var/www/tonky.cc"
SSH_HOST = "ubuntu@18.188.107.225"
HEX_DIGEST = re.compile(r"[a-f0-9]{64}")
UPLOAD_DIRECTORY = re.compile(r"/tmp/openclonk-upload\.[a-zA-Z0-9]+")
MODULES = ("assets", "openclonk", "profiles", "shell", "storage")
STATIC_FILES = ("index.html", "style.css", "openclonk.wasm", "asset-manifest.json")


def digest_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def build_web(build_dir, jobs):
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        raise ValueError(f"Configure the Emscripten build first. Missing {cache}")
    text = cache.read_text(encoding="utf-8")
    configured_cmake = re.search(r"^CMAKE_COMMAND:INTERNAL=(.+)$", text, re.MULTILINE)
    cmake = configured_cmake[1].strip() if configured_cmake else shutil.which("cmake")
    if not cmake:
        raise ValueError("CMake was not found")
    environ = os.environ.copy()
    paths = [str(Path(cmake).parent)]
    sdk = Path(environ.get("EMSDK") or build_dir.parent / "emsdk-4.0.23")
    if (sdk / "upstream" / "emscripten").is_dir():
        paths += [str(sdk), str(sdk / "upstream" / "emscripten")]
        if (sdk / ".emscripten").is_file():
            environ.setdefault("EM_CONFIG", str(sdk / ".emscripten"))
    environ["PATH"] = os.pathsep.join(paths + [environ.get("PATH", "")])
    subprocess.run([cmake, "--build", str(build_dir), "--parallel", str(jobs),
                    "--target", "web-assets"], env=environ, check=True)


def verified_packs(distribution):
    manifest = json.loads((distribution / "asset-manifest.json").read_text(encoding="utf-8"))
    build_id = manifest["buildId"]
    entries = manifest["entries"]
    allowed = set(GROUPS) | {MUSIC_GROUP}
    names = [entry["path"] for entry in entries]
    if (manifest["version"] != 1 or not HEX_DIGEST.fullmatch(build_id) or
            not set(GROUPS) <= set(names) <= allowed or len(set(names)) != len(names) or
            build_manifest(entries)["buildId"] != build_id):
        raise ValueError("The built asset manifest is inconsistent")
    for entry in entries:
        name = entry["path"]
        relative = f"assets/{build_id}/{name}"
        pack = distribution / relative
        if (entry["required"] is not (name != MUSIC_GROUP) or pack.stat().st_size != entry["size"] or
                digest_file(pack) != entry["sha256"]):
            raise ValueError(f"Asset pack failed verification: {name}")
        yield relative, entry["sha256"]


def package_release(distribution, archive):
    with tempfile.TemporaryDirectory(prefix="openclonk-package-") as temporary:
        stage = Path(temporary)
        release = stage / "release"
        release.mkdir()
        files = {}
        for relative, digest in verified_packs(distribution):
            # Existing releases in the build directory are deliberately excluded.
            output = release / relative
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(distribution / relative, output)
            files[relative] = (digest, output.stat().st_size)

        for name in STATIC_FILES + tuple(f"{module}.mjs" for module in MODULES):
            source = distribution / name
            published = release / (source.stem + ".js" if source.suffix == ".mjs" else name)
            if source.suffix in (".mjs", ".html"):
                contents = source.read_text(encoding="utf-8")
                # Ubuntu Nginx serves .js with a JavaScript MIME type out of the box.
                for module in MODULES:
                    contents = contents.replace(f"./{module}.mjs", f"./{module}.js")
                published.write_text(contents, encoding="utf-8", newline="\n")
            else:
                shutil.copyfile(source, published)
            files[published.name] = (digest_file(published), published.stat().st_size)

        index = "".join(f"{digest}  {name}\n" for name, (digest, _) in sorted(files.items()))
        release_id = hashlib.sha256(index.encode("ascii")).hexdigest()
        shell = (release / "index.html").read_text(encoding="utf-8")
        entry = '<script type="module" src="./shell.js"></script>'
        if shell.count("<head>") != 1 or "<base" in shell or shell.count(entry) != 1:
            raise ValueError("Cannot insert the release check in the launcher")
        base = f'<base href="./releases/{release_id}/" data-openclonk-release="{release_id}">'
        bootstrap = Path(__file__).with_name("release-bootstrap.js").read_text(encoding="utf-8")
        launcher = shell.replace("<head>", "<head>\n  " + base)
        launcher = launcher.replace(entry, f'<script type="module">\n{bootstrap}</script>')
        (stage / "index.html").write_text(launcher, encoding="utf-8")
        (stage / "SHA256SUMS").write_text(index, encoding="ascii", newline="\n")
        archive.parent.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive, "w:gz", compresslevel=1) as bundle:
            for name in ("index.html", "SHA256SUMS", "release"):
                bundle.add(stage / name, arcname=name)
    return release_id, files


def ssh_options(identity):
    options = ["-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes", "-o", "ConnectTimeout=10"]
    if identity:
        try:
            with identity.open("rb"):
                pass
        except OSError as error:
            raise ValueError(f"SSH identity is unavailable to this account: {identity}") from error
        options += ["-o", "IdentitiesOnly=yes", "-i", str(identity)]
    return options


@contextmanager
def remote_upload(host, options):
    ssh = ["ssh", *options, host]
    result = subprocess.run([*ssh, "mktemp -d /tmp/openclonk-upload.XXXXXXXX"],
                            capture_output=True, text=True)
    if result.returncode:
        raise ValueError(result.stderr.strip() or "SSH could not create the upload directory")
    upload = result.stdout.strip()
    if not UPLOAD_DIRECTORY.fullmatch(upload):
        raise ValueError("Unexpected upload directory returned by the server")
    try:
        yield ssh, upload
    finally:
        cleanup = f'rm -f -- {upload}/release.tgz && rmdir -- {upload}'
        subprocess.run([*ssh, cleanup], check=False)


def deploy(archive, release_id, files, host, options):
    archive_hash = digest_file(archive)
    publisher = Path(__file__).with_name("publish-release.sh").read_bytes().replace(b"\r\n", b"\n")
    with remote_upload(host, options) as (ssh, upload):
        subprocess.run(["scp", *options, str(archive), f"{host}:{upload}/release.tgz"], check=True)
        command = ["sudo", "-n", "bash", "-s", "--",
                   WEB_ROOT, f"{upload}/release.tgz", archive_hash, release_id]
        subprocess.run([*ssh, shlex.join([*command, "stage"])], input=publisher, check=True)
        verify_public_files(release_id, files)
        subprocess.run([*ssh, shlex.join([*command, "activate"])], input=publisher, check=True)
    with urlopen(SITE + "?scenario=SlimeWorld", timeout=30) as response:
        page = response.read(128 * 1024).decode("utf-8")
        if f'data-openclonk-release="{release_id}"' not in page:
            raise ValueError("The public launcher is not serving the newly published release")


def verify_public_files(release_id, files):
    base = f"{SITE}releases/{release_id}/"
    for name, (_, size) in files.items():
        with urlopen(Request(base + name, method="HEAD"), timeout=30) as response:
            if response.headers.get("Content-Length") != str(size):
                raise ValueError(f"{name} has an unexpected HTTP content length")
            mime = response.headers.get_content_type()
            if name.endswith(".js") and mime not in ("text/javascript", "application/javascript"):
                raise ValueError(f"{name} has unexpected HTTP Content-Type {mime}")
            if name.endswith(".wasm") and mime != "application/wasm":
                raise ValueError(f"{name} has unexpected HTTP Content-Type {mime}")
    for name in ("openclonk.wasm", "asset-manifest.json", "shell.js"):
        with urlopen(base + name, timeout=30) as response:
            digest = hashlib.sha256()
            for block in iter(lambda: response.read(1024 * 1024), b""):
                digest.update(block)
            if digest.hexdigest() != files[name][0]:
                raise ValueError(f"Public bytes differed from the built release for {name}")


def default_identity():
    override = os.environ.get("SYNC_PEM")
    if override:
        return Path(override).expanduser()
    home = Path.home()
    return next((path for path in (home / "awsIrcBouncer.pem",
                                   home / "Downloads" / "awsIrcBouncer.pem",
                                   home / "tonky-cc.pem") if path.is_file()), None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    local_app_data = os.environ.get("LOCALAPPDATA")
    default_build = Path(local_app_data) / "OpenClonkBuild/wasm-4.0.23" if local_app_data else Path("out/wasm")
    parser.add_argument("--build-dir", type=Path, default=default_build)
    parser.add_argument("--skip-build", action="store_true", help="deploy the already staged web distribution")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    parser.add_argument("--host", default=os.environ.get("SYNC_HOST") or SSH_HOST)
    parser.add_argument("--identity", type=Path, default=default_identity())
    parser.add_argument("--prepare-only", type=Path, metavar="ARCHIVE", help="write a local archive without connecting")
    args = parser.parse_args()
    if args.jobs < 1 or not re.fullmatch(r"[a-zA-Z0-9_][a-zA-Z0-9._-]*@[a-zA-Z0-9][a-zA-Z0-9.-]*", args.host):
        parser.error("Use positive --jobs and an SSH host of the form user@hostname")
    build_dir = args.build_dir.expanduser().resolve()
    try:
        options = ssh_options(args.identity) if not args.prepare_only else None
        if not args.skip_build:
            build_web(build_dir, args.jobs)
        with tempfile.TemporaryDirectory(prefix="openclonk-upload-") as temporary:
            archive = args.prepare_only or Path(temporary) / "release.tgz"
            release_id, files = package_release(build_dir / "web", archive)
            print(f"Prepared {release_id} ({archive.stat().st_size:,} bytes)", flush=True)
            if not args.prepare_only:
                deploy(archive, release_id, files, args.host, options)
                print(SITE + "?scenario=SlimeWorld")
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"OpenClonk deployment failed: {error}\n")


if __name__ == "__main__":
    main()
