#!/usr/bin/env bash
# Render a ProfileSlice replay (from tools/profile_slice.sh --record) to a video.
#
# Plays the replay in the GUI build with --capture-frames, which saves an
# image of the whole landscape every N frames, and stitches them with ffmpeg.
# A game window opens while this runs.
#
# Usage: tools/render_replay.sh REPLAY [--build DIR] [--out FILE.mp4]
#                               [--interval N] [--fps N] [--timeout SEC]
#
# --build     GUI build directory (default: build); macOS app bundle or plain binary
# --interval  capture every N game frames (default 3)
# --fps       video frame rate (default 30; the game runs at ~36 frames/s,
#             so interval 3 at 30 fps is about 2.5x real time)

set -euo pipefail

src_dir="$(cd "$(dirname "$0")/.." && pwd)"
build_dir="$src_dir/build"
replay=""
out=""
interval=3
fps=30
timeout_sec=900

while [ $# -gt 0 ]; do
	case "$1" in
		--build) build_dir="$(cd "$2" && pwd)"; shift 2 ;;
		--out) out="$2"; shift 2 ;;
		--interval) interval="$2"; shift 2 ;;
		--fps) fps="$2"; shift 2 ;;
		--timeout) timeout_sec="$2"; shift 2 ;;
		-h|--help) sed -n '2,14p' "$0"; exit 0 ;;
		-*) echo "Unknown argument: $1" >&2; exit 2 ;;
		*) replay="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; shift ;;
	esac
done
[ -n "$replay" ] && [ -e "$replay" ] || { echo "Usage: $0 REPLAY [options] (see --help)" >&2; exit 2; }
command -v ffmpeg >/dev/null || { echo "ffmpeg not found" >&2; exit 2; }

if [ -x "$build_dir/openclonk.app/Contents/MacOS/openclonk" ]; then
	game="$build_dir/openclonk.app/Contents/MacOS/openclonk"
elif [ -x "$build_dir/openclonk" ]; then
	game="$build_dir/openclonk"
else
	echo "No GUI openclonk in $build_dir (build the 'openclonk' target)" >&2; exit 2
fi
# Game data: the macOS app bundle contains it; elsewhere the engine looks for
# a planet/ folder next to the executable (or packed groups).
if [ ! -d "$build_dir/openclonk.app" ] && [ ! -e "$build_dir/System.ocg" ] && [ ! -e "$build_dir/planet" ]; then
	ln -s "$src_dir/planet" "$build_dir/planet"
fi

work="$(mktemp -d "${TMPDIR:-/tmp}/oc-render.XXXXXX")"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/userdata" "$work/frames"
[ -n "$out" ] || out="${replay%.*}.mp4"

# Own config: windowed, silent, no intro, separate user data.
config="$work/userdata/config.txt"
cat > "$config" <<EOF
[General]
UserDataPath="$work/userdata/"
Participants=""
FirstStart=0
[Graphics]
Windowed=1
WindowX=1280
WindowY=720
ShowStartupMessages=0
[Sound]
Sound=0
Music=0
MenuMusic=0
MenuSound=0
EOF

# The replay refers to the folder its scenario came from.
ln -s "$src_dir/planet/Tests.ocf" "$work/userdata/Tests.ocf"

log="$work/game.log"
# --fullscreen means game mode instead of the editor; the config keeps it windowed.
"$game" --fullscreen --config="$config" --language=US --unthrottled \
	--capture-frames="$work/frames" --capture-interval="$interval" "$replay" > "$log" 2>&1 &
pid=$!

# The replay keeps showing the game after the scenario ends, so stop it
# once the scenario reports it is done.
deadline=$((SECONDS + timeout_sec))
until grep -q 'ProfileSlice: done' "$log" "$work/userdata/OpenClonk.log" 2>/dev/null; do
	kill -0 "$pid" 2>/dev/null || break
	# A fatal error leaves the game waiting on an error dialog
	if grep -q 'FATAL ERROR\|Error opening system group' "$log" "$work/userdata/OpenClonk.log" 2>/dev/null; then
		echo "The game reported a fatal error" >&2; break
	fi
	[ $SECONDS -lt $deadline ] || { echo "Timeout after ${timeout_sec}s" >&2; break; }
	sleep 1
done
sleep 2  # let the last image finish writing
# The macOS app does not always react to SIGTERM, so follow up with SIGKILL.
kill "$pid" 2>/dev/null || true
for _ in 1 2 3 4 5; do kill -0 "$pid" 2>/dev/null || break; sleep 1; done
kill -9 "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true

count=$(ls "$work/frames" | wc -l | tr -d ' ')
if [ "$count" -eq 0 ]; then
	echo "No frames captured. Game log:" >&2
	tail -30 "$log" "$work/userdata/OpenClonk.log" 2>/dev/null >&2
	exit 1
fi

ffmpeg -loglevel error -y -framerate "$fps" -pattern_type glob -i "$work/frames/frame*.png" \
	-vf "pad=ceil(iw/2)*2:ceil(ih/2)*2" -c:v libx264 -pix_fmt yuv420p -crf 20 "$out"
echo "Rendered $count frames to $out"
