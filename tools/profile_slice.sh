#!/usr/bin/env bash
# Run the Tests.ocf/ProfileSlice.ocs scenario with the headless server.
#
# Without --profile this is a smoke test: it fails if the scenario does not
# finish, if any script error is logged, or if the engine does not shut down.
# With --profile the run is recorded with xctrace (macOS) or perf (Linux).
#
# Usage: tools/profile_slice.sh [--build DIR] [--length 1|4|16] [--seed N] [--record]
#                               [--profile] [--out DIR] [--timeout SEC]
#
# --seed N   random seed (default 1); same seed + same engine = identical game,
#            which the "checksum" line in the output lets you compare
# --record   also save a replay (in userdata/Records.ocf/) for
#            tools/render_replay.sh. Timings read 0 in this mode: the engine
#            hides wall clock time from scripts while recording.
#
# The run uses its own config and user data directory below the output
# directory, so it never touches your player files or settings.

set -euo pipefail

src_dir="$(cd "$(dirname "$0")/.." && pwd)"
build_dir="$src_dir/build"
length=1
profile=0
seed=1
record=0
out_dir=""
timeout_sec=600

while [ $# -gt 0 ]; do
	case "$1" in
		--build) build_dir="$(cd "$2" && pwd)"; shift 2 ;;
		--length) length="$2"; shift 2 ;;
		--profile) profile=1; shift ;;
		--seed) seed="$2"; shift 2 ;;
		--record) record=1; shift ;;
		--out) out_dir="$2"; shift 2 ;;
		--timeout) timeout_sec="$2"; shift 2 ;;
		-h|--help) sed -n '2,18p' "$0"; exit 0 ;;
		*) echo "Unknown argument: $1" >&2; exit 2 ;;
	esac
done

server="$build_dir/openclonk-server"
[ -x "$server" ] || { echo "No openclonk-server in $build_dir (build it first)" >&2; exit 2; }
[ -n "$out_dir" ] || out_dir="$build_dir/profile-slice/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out_dir/userdata"
out_dir="$(cd "$out_dir" && pwd)"

# Game data: use packed groups if the build made them, otherwise link the
# unpacked planet folders next to the executable (macOS looks there), and
# planet/ itself (Linux looks for a planet folder next to the executable).
if [ ! -e "$build_dir/System.ocg" ]; then
	for group in "$src_dir"/planet/*.oc[dgf]; do
		ln -sfn "$group" "$build_dir/$(basename "$group")"
	done
fi
[ -e "$build_dir/planet" ] || ln -s "$src_dir/planet" "$build_dir/planet"

config="$out_dir/userdata/config.txt"
printf '[General]\nUserDataPath="%s/userdata/"\nParticipants=""\n' "$out_dir" > "$config"

log="$out_dir/server.log"
args=(--unthrottled "--config=$config" --language=US "--seed=$seed" "--scenpar=Length=$length")
[ "$record" = 1 ] && args+=(--record)
args+=("$src_dir/planet/Tests.ocf/ProfileSlice.ocs")

# The server quits on EOF on stdin, so feed it from a pipe that stays open
# until the scenario reports it is done (or the server dies / times out).
# (A named FIFO does not work here: macOS poll() never reports its EOF.)
pidfile="$out_dir/server.pid"
rm -f "$pidfile"
hold_stdin() {
	local deadline=$((SECONDS + timeout_sec))
	while [ ! -s "$pidfile" ]; do sleep 0.2; done
	local pid; pid="$(cat "$pidfile")"
	until grep -q 'ProfileSlice: done' "$log" 2>/dev/null; do
		kill -0 "$pid" 2>/dev/null || return 0
		if [ $SECONDS -ge $deadline ]; then
			echo "Timeout after ${timeout_sec}s, killing server" >&2
			kill "$pid" 2>/dev/null || true
			return 0
		fi
		sleep 1
	done
	# Profilers do not pass our stdin on to the server, so end it directly.
	# (The plain run instead exits on EOF, which also covers clean shutdown.)
	if [ "$profile" = 1 ]; then
		sleep 1
		# Match on our unique config path, but only signal the server itself:
		# the profiler's own command line contains the same arguments.
		for p in $(pgrep -f -- "--config=$config"); do
			case "$(ps -o comm= -p "$p")" in
				*openclonk-server) kill -TERM "$p" ;;
			esac
		done
	fi
}

cd "$build_dir"
: > "$log"
if [ "$profile" = 1 ]; then
	case "$(uname)" in
		Darwin)
			hold_stdin | xctrace record --quiet --template 'Time Profiler' --output "$out_dir/slice.trace" \
				--target-stdout "$log" --launch -- "$server" "${args[@]}" &
			;;
		Linux)
			hold_stdin | perf record -g -o "$out_dir/perf.data" -- "$server" "${args[@]}" > "$log" 2>&1 &
			;;
		*) echo "--profile is only supported on macOS and Linux" >&2; exit 2 ;;
	esac
else
	hold_stdin | "$server" "${args[@]}" > "$log" 2>&1 &
fi
echo $! > "$pidfile"
wait $! || true

# (|| true: with pipefail a log without these lines must not end the script
# before the failure report below)
{ grep 'ProfileSlice:' "$log" || true; } | sed 's/^\[[0-9:]*\] //'

failed=0
if ! grep -q 'ProfileSlice: done' "$log"; then echo "FAIL: scenario did not finish" >&2; failed=1; fi
if grep -q 'ERROR' "$log"; then echo "FAIL: errors in log:" >&2; grep -B3 'ERROR' "$log" | head -40 >&2; failed=1; fi
if grep -q 'C4AulScriptEngine linked' "$log" && ! grep -q 'C4AulScriptEngine linked - .* 0 errors' "$log"; then echo "FAIL: script compile errors" >&2; failed=1; fi
if [ "$profile" = 0 ] && ! grep -q 'Engine shut down' "$log"; then echo "FAIL: engine did not shut down cleanly" >&2; failed=1; fi

echo "Log: $log"
if [ "$record" = 1 ]; then
	# Look for the replay (directory or packed file, depending on the build).
	replay="$(ls -dt "$out_dir"/userdata/Records.ocf/*.oc[sr] 2>/dev/null | head -1 || true)"
	if [ -n "$replay" ]; then echo "Replay: $replay"; else echo "FAIL: no replay was written" >&2; failed=1; fi
fi
[ "$profile" = 1 ] && [ "$(uname)" = Darwin ] && echo "Trace: $out_dir/slice.trace (open with Instruments, or tools/profile_slice_report.py)"
[ "$profile" = 1 ] && [ "$(uname)" = Linux ] && echo "Profile: $out_dir/perf.data (perf report -i ...)"
exit $failed
