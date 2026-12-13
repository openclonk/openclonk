#!/usr/bin/env python3
"""Launch the Pump Hose Flow test scenario or capture it at a game frame."""

import argparse
import os
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parent.parent
MATERIALS = ("water", "oil", "lava", "acid", "empty")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("material", choices=MATERIALS, nargs="?", default="water")
    engine = parser.add_mutually_exclusive_group()
    engine.add_argument("--build", type=Path, help="Build directory containing the updated engine")
    engine.add_argument("--engine", type=Path, help="Path to the updated engine executable")
    parser.add_argument("--capture-frame", type=int, help="Capture a frame in a hidden window and exit")
    parser.add_argument("--switch-to", choices=MATERIALS, help="Switch feed 30 frames before capture")
    parser.add_argument("--out", type=Path, help="Output directory for logs and captures")
    args = parser.parse_args()
    if args.capture_frame is not None and args.capture_frame < 1:
        parser.error("--capture-frame must be positive")
    if args.switch_to and (args.capture_frame is None or args.capture_frame <= 30 or args.switch_to == args.material):
        parser.error("--switch-to requires a different material and a capture frame above 30")

    cmd = [
        sys.executable, str(ROOT / "tools" / "oc_run.py"),
        str(ROOT / "planet" / "Tests.ocf" / "PumpHoseFlow.ocs"),
        "--mode", "gui", "--seed", "1",
        "--scenpar", f"FlowMaterial={MATERIALS.index(args.material) + 1}",
    ]
    build = args.build
    local_build = ROOT / "build" / "pump-hose"
    if not build and not args.engine:
        binary = local_build / ("openclonk.exe" if os.name == "nt" else "openclonk")
        if binary.is_file():
            build = local_build
    if build:
        cmd += ["--build", str(build)]
    if args.engine:
        cmd += ["--engine", str(args.engine)]
    if args.out:
        cmd += ["--out", str(args.out)]
    if args.capture_frame is None:
        cmd += ["--visible", "--timeout", "86400"]
    else:
        frame = args.capture_frame
        name = args.material
        actions = []
        if args.switch_to:
            selection = MATERIALS.index(args.switch_to) + 1
            actions.append(f'f{frame - 30}:script:GameCall("SetHoseFeed", {selection})')
            name = f"{name}-to-{args.switch_to}"
        actions.append(f"f{frame}:screen:{name}.png")
        cmd += ["--unthrottled", "--frames", str(frame + 6), "--actions", ";".join(actions)]

    env = os.environ.copy()
    if os.name == "nt" and build and build.resolve() == local_build:
        local_runtime = ROOT / "build" / "hose-toolchain" / "msys64" / "ucrt64" / "bin"
        if local_runtime.is_dir():
            env["PATH"] = str(local_runtime) + os.pathsep + env["PATH"]
    return subprocess.call(cmd, env=env)


if __name__ == "__main__":
    sys.exit(main())
