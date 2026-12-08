#!/usr/bin/env python3
"""Unified isolated OpenClonk runner for headless, GUI, UI-capture, and scripted debug runs.

Handles isolated config/userdata, silent windowed defaults, optional auto-generated
dummy player profile (avoiding first-run/new-player popups), data path wiring,
timeouts, merged stdout + OpenClonk.log error scanning, and structured JSON output.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

REPO = Path(__file__).resolve().parents[1]
ERROR_RE = re.compile(
    r"^(?:\[[\d:]+\] )?((?:FATAL )?ERROR: .*|.*Assertion.*failed.*|==\d+==ERROR: \w+Sanitizer.*)$",
    re.M,
)
SYNC_RE = re.compile(r"Quitting (?:after|on game over at frame) (\d+)(?: frames)?, sync value ([0-9a-f]+) \((.*)\)")
CAPTURE_RE = re.compile(r"OCDEBUG_CAPTURE: ([^\r\n]+)")


def find_engine(mode: str, build_dir: Path) -> Path:
    exe = ".exe" if os.name == "nt" else ""
    if mode == "headless":
        candidates = [
            build_dir / f"openclonk-server{exe}",
            REPO / "build-authoring-headless" / f"openclonk-server{exe}",
        ]
    else:
        candidates = [
            build_dir / "openclonk.app/Contents/MacOS/openclonk",
            build_dir / f"openclonk{exe}",
        ]
    for c in candidates:
        if c.is_file():
            return c.resolve()
    raise FileNotFoundError(
        f"Engine binary not found for mode={mode} in {build_dir}. "
        f"Build with: ninja -C {build_dir.name} {'openclonk-server' if mode == 'headless' else 'openclonk'}"
    )


def make_dummy_player(userdata: Path, name: str = "Tester") -> Path:
    player = userdata / f"{name}.ocp"
    player.mkdir(parents=True, exist_ok=True)
    (player / "Player.txt").write_text(f"[Player]\nName={name}\n", encoding="utf-8")
    return player


def split_inline_actions(actions: str) -> list[str]:
    """Split inline actions on unescaped ';'."""
    items: list[str] = []
    buf: list[str] = []
    i = 0
    while i < len(actions):
        if actions[i] == "\\" and i + 1 < len(actions) and actions[i + 1] == ";":
            buf.append("\\;")
            i += 2
        elif actions[i] == ";":
            items.append("".join(buf))
            buf = []
            i += 1
        else:
            buf.append(actions[i])
            i += 1
    items.append("".join(buf))
    return items


def rewrite_action_paths(actions: str, out_dir: Path, mode: str) -> tuple[str, int]:
    """Resolve relative paths in screen:/world: actions against out_dir and count expected captures."""
    parts = []
    expected_captures = 0
    for raw in split_inline_actions(actions):
        item = raw.strip()
        if not item:
            continue
        if mode == "headless" and item[0].lower() == "r":
            raise ValueError(f"Render-frame action {item!r} is not supported in --mode headless")
        segs = item.split(":", 2)
        if len(segs) == 3 and segs[1].strip().lower() in ("screen", "world"):
            if mode == "headless":
                raise ValueError(f"Capture action {item!r} requires --mode gui")
            expected_captures += 1
            target = Path(segs[2].strip())
            if not target.is_absolute():
                target = (out_dir / target).resolve()
            target.parent.mkdir(parents=True, exist_ok=True)
            parts.append(f"{segs[0]}:{segs[1]}:{target}")
        else:
            parts.append(item)
    return ";".join(parts), expected_captures


def run(args: argparse.Namespace) -> dict:
    build_dir = args.build.resolve()
    engine = args.engine.resolve() if args.engine else find_engine(args.mode, build_dir)
    if not engine.is_file():
        raise FileNotFoundError(f"Engine binary not found: {engine}")

    if args.out:
        out_dir = args.out.resolve()
        out_dir.mkdir(parents=True, exist_ok=True)
    else:
        out_dir = Path(tempfile.mkdtemp(prefix="oc-run-")).resolve()

    userdata = out_dir / "userdata"
    userdata.mkdir(parents=True, exist_ok=True)
    # System.ocg is opened before --data is processed; link or copy it into userdata.
    sys_dst = userdata / "System.ocg"
    sys_src = REPO / "planet" / "System.ocg"
    if sys_src.exists() and not sys_dst.exists():
        try:
            sys_dst.symlink_to(sys_src, target_is_directory=True)
        except OSError:
            shutil.copytree(sys_src, sys_dst)

    w, h = 1280, 720
    if args.size:
        m = re.fullmatch(r"(\d+)x(\d+)", args.size)
        if not m:
            raise ValueError(f"--size expects WxH, got {args.size!r}")
        w, h = int(m.group(1)), int(m.group(2))

    player_path: Path | None = None
    if args.player:
        src_p = args.player.resolve()
        dst_p = userdata / src_p.name
        if not dst_p.exists():
            (shutil.copytree if src_p.is_dir() else shutil.copy2)(src_p, dst_p)
        player_path = dst_p
    elif not args.no_player:
        player_path = make_dummy_player(userdata)

    ud_str = str(userdata).replace("\\", "\\\\") + ("\\\\" if os.name == "nt" else "/")
    participants = player_path.name if (player_path and args.startup) else ""
    vsync = 0 if (args.mode == "gui" and not args.visible) else 1
    config = out_dir / "config.txt"
    config.write_text(
        f'[General]\nUserDataPath="{ud_str}"\nParticipants="{participants}"\nLanguageEx="US"\nFirstStart=0\n'
        f"[Graphics]\nWindowed=1\nWindowX={w}\nWindowY={h}\nResX={w}\nResY={h}\nShowStartupMessages=0\nVSync={vsync}\n"
        f"[Sound]\nSound=0\nMusic=0\nFEMusic=0\nMenuMusic=0\nMenuSound=0\n",
        encoding="utf-8",
    )

    cmd = [
        str(engine),
        "--nonetwork",
        f"--config={config}",
        "--language=US",
        f"--data={REPO / 'planet'}",
    ]
    if args.mode == "gui":
        cmd.append("--fullscreen")
        if not args.visible:
            cmd.append("--hidden-window")
    if args.unthrottled:
        cmd.append("--unthrottled")
    if args.seed is not None:
        cmd.append(f"--seed={args.seed}")
    if args.frames is not None:
        cmd.append(f"--quit-after-frames={args.frames}")
    if args.quit_on_gameover:
        cmd.append("--quit-on-gameover")
    if args.save_at_frame:
        cmd.append(f"--save-at-frame={args.save_at_frame}")
    if args.startup:
        cmd.append(f"--startup={args.startup}")
    for sp in args.scenpar:
        cmd.append(f"--scenpar={sp}")

    captures_dir = out_dir / "captures"
    if args.capture_mode or args.capture_at or args.capture_interval:
        captures_dir.mkdir(parents=True, exist_ok=True)
        cmd.append(f"--capture-frames={captures_dir}")
        if args.capture_mode:
            cmd.append(f"--capture-mode={args.capture_mode}")
        if args.capture_at:
            cmd.append(f"--capture-at-frames={args.capture_at}")
        if args.capture_interval:
            cmd.append(f"--capture-interval={args.capture_interval}")

    expected_captures = 0
    if args.actions:
        actions = args.actions
        if not actions.startswith("@"):
            actions, expected_captures = rewrite_action_paths(actions, out_dir, args.mode)
        cmd.append(f"--debug-actions={actions}")

    if args.scenario:
        cmd.append(str(args.scenario.resolve()))
    if player_path and args.scenario:
        cmd.append(str(player_path))

    env = os.environ.copy()
    planet_dir = REPO / "planet"
    if "OC_SYSTEM_DATA_PATH" not in env and (planet_dir / "System.ocg").exists():
        env["OC_SYSTEM_DATA_PATH"] = str(planet_dir)

    log_path = out_dir / "engine.log"
    start = time.monotonic()
    timed_out = False
    with log_path.open("w", encoding="utf-8") as log_file:
        proc = subprocess.Popen(
            cmd,
            cwd=REPO,
            env=env,
            stdin=subprocess.PIPE,
            stdout=log_file,
            stderr=subprocess.STDOUT,
        )
        try:
            exit_code = proc.wait(timeout=args.timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            proc.terminate()
            try:
                exit_code = proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                exit_code = proc.wait()
        finally:
            if proc.stdin and not proc.stdin.closed:
                proc.stdin.close()

    elapsed = round(time.monotonic() - start, 2)
    native_log = userdata / "OpenClonk.log"
    text = log_path.read_text(errors="replace")
    if native_log.is_file():
        text += "\n" + native_log.read_text(errors="replace")

    errors = list(dict.fromkeys(ERROR_RE.findall(text)))
    sync_m = SYNC_RE.search(text)
    sync = (
        {"frames": int(sync_m.group(1)), "hash": sync_m.group(2), "details": sync_m.group(3)}
        if sync_m
        else None
    )
    captures = list(dict.fromkeys(CAPTURE_RE.findall(text)))
    ok_captures = [c for c in captures if "ok=1" in c]
    failed_captures = [c for c in captures if "ok=0" in c]
    pngs = sorted(str(p) for p in out_dir.rglob("*.png"))

    problems: list[str] = []
    if timed_out:
        problems.append(f"Timed out after {args.timeout}s")
    # C4XRV_Completed=0 (GameOver) and C4XRV_Aborted=2 (normal quit without GameOver) are both clean exits.
    valid_codes = (0, 2)
    if not timed_out and exit_code not in valid_codes:
        problems.append(f"Unexpected exit code {exit_code}")
    if failed_captures:
        problems.append(f"{len(failed_captures)} capture(s) failed: {failed_captures[0]}")
    if expected_captures and len(ok_captures) < expected_captures:
        problems.append(f"Expected {expected_captures} capture(s), got {len(ok_captures)} successful")
    if errors:
        problems.append(f"{len(errors)} error(s) in logs: {errors[0]}")

    result = {
        "success": not problems,
        "mode": args.mode,
        "elapsed_s": elapsed,
        "exit_code": exit_code,
        "timed_out": timed_out,
        "command": cmd,
        "out_dir": str(out_dir),
        "log": str(log_path),
        "sync": sync,
        "captures": captures,
        "pngs": pngs,
        "errors": errors[:20],
        "problems": problems,
    }
    (out_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("scenario", nargs="?", type=Path, help="Optional .ocs scenario or replay to launch")
    p.add_argument("--mode", choices=["headless", "gui"], default="headless")
    p.add_argument("--build", type=Path, default=REPO / "build", help="Build directory (default: build)")
    p.add_argument("--engine", type=Path, help="Override engine executable path")
    p.add_argument("--out", type=Path, help="Output directory for logs, captures, result.json (default: temp dir)")
    p.add_argument("--size", default="1280x720", help="Window size WxH for GUI mode (default: 1280x720)")
    p.add_argument("--visible", action="store_true", help="Show a visible GUI window (default in gui mode: hidden background window)")
    p.add_argument("--startup", help="Startup menu screen (main, scen, netscen, net, options, plrsel)")
    p.add_argument("--player", type=Path, help="Existing .ocp player profile to copy")
    p.add_argument("--no-player", action="store_true", help="Do not create or attach a dummy player")
    p.add_argument("--unthrottled", action="store_true", help="Run simulation ticks unthrottled")
    p.add_argument("--seed", type=int, help="Fixed random seed")
    p.add_argument("--frames", type=int, help="Quit after N simulation frames (--quit-after-frames)")
    p.add_argument("--quit-on-gameover", action="store_true", help="Quit cleanly as soon as GameOver() is reached")
    p.add_argument("--save-at-frame", help="Save game at frame N (N:path)")
    p.add_argument("--scenpar", action="append", default=[], help="Scenario parameter Name=Value (repeatable)")
    p.add_argument("--capture-mode", choices=["world", "screen"], help="Enable frame capture mode")
    p.add_argument("--capture-at", help="Comma-separated frame numbers to capture (e.g. 1,60,120)")
    p.add_argument("--capture-interval", type=int, help="Capture every N frames")
    p.add_argument("--actions", help="Semicolon-separated --debug-actions spec or @file")
    p.add_argument("--timeout", type=float, default=90, help="Timeout in seconds (default: 90)")
    p.add_argument("--json", action="store_true", help="Print full JSON result to stdout")
    args = p.parse_args()
    try:
        res = run(args)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(res, indent=2))
    else:
        status = "PASS" if res["success"] else "FAIL"
        print(f"{status} ({res['elapsed_s']}s, exit={res['exit_code']}) -> {res['out_dir']}")
        if res["sync"]:
            print(f"  sync: {res['sync']['hash']} (frames={res['sync']['frames']}, {res['sync']['details']})")
        for png in res["pngs"]:
            print(f"  png:  {png}")
        for prob in res["problems"]:
            print(f"  PROBLEM: {prob}")
    return 0 if res["success"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
