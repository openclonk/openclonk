#!/usr/bin/env python3
"""Smoke test: load every scenario in planet/Tests.ocf and simulate it.

Each scenario runs in the headless server with a local player for a fixed
number of frames (--quit-after-frames). A scenario fails if the server
crashes, hangs, exits before reaching the frame limit, or logs a script
error the scenario does not expect.

usage: ci_scenarios.py <build dir> [scenario name ...]
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, WINDOWS, provide_data

TESTS = os.path.join(SRC, 'planet', 'Tests.ocf')
FRAMES = 5000
TIMEOUT = 180

# Per-scenario settings, scenarios not listed here use the defaults:
#   frames:  frame budget
#   timeout: seconds before the run counts as hung
#   expect: regexes for ERROR lines the scenario provokes on purpose
#   skip:    reason not to run it at all
SCENARIOS = {
	# Benchmark rounds double the object count each time: stop after the
	# first rounds, later ones take minutes.
	'Benchmarks.ocs': {'frames': 700},
	# Objects.c refers to object numbers that do not exist (anymore).
	'ColorfulLights.ocs': {'expect': [r"'->': invalid target type nil"]},
	# Exists to test script error reporting: the syntax error must be logged.
	'ScriptError1.ocs': {'expect': [r"expected, but found identifier .*Script\.c:18:"]},
}

# Script errors (compile and runtime) and engine errors (LogFatal) are logged
# as "ERROR: ..." and "FATAL ERROR: ...". Assertion messages go to stderr.
ERROR_LINE = re.compile(r'^(?:\[[\d:]+\] )?((?:FATAL )?ERROR: .*|.*Assertion.*failed.*)$', re.M)
QUIT_LINE = 'Quitting after'


def make_userdata():
	userdata = tempfile.mkdtemp(prefix='oc-ci-')
	with open(os.path.join(userdata, 'config.txt'), 'w') as f:
		path = os.path.join(userdata, '').replace('\\', '\\\\')
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
	player = os.path.join(userdata, 'Tester.ocp')
	os.mkdir(player)
	with open(os.path.join(player, 'Player.txt'), 'w') as f:
		f.write('[Player]\nName=Tester\n')
	return userdata


def run(server, name, settings):
	"""Run one scenario, return (ok, message, seconds, log)."""
	frames = settings.get('frames', FRAMES)
	timeout = settings.get('timeout', TIMEOUT)
	userdata = make_userdata()
	log_path = os.path.join(userdata, 'server.log')
	args = [server, '--unthrottled', '--config=' + os.path.join(userdata, 'config.txt'),
	        '--language=US', '--seed=1', '--quit-after-frames=%d' % frames,
	        os.path.join(TESTS, name)]
	# Most test scenarios only start their tests once a player joins.
	args.append(os.path.join(userdata, 'Tester.ocp'))
	start = time.time()
	with open(log_path, 'w') as log:
		# The server quits when stdin closes, so keep a pipe open.
		proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		try:
			code = proc.wait(timeout=timeout)
			timed_out = False
		except subprocess.TimeoutExpired:
			proc.kill()
			code = proc.wait()
			timed_out = True
		proc.stdin.close()
	seconds = time.time() - start
	with open(log_path, errors='replace') as f:
		text = f.read()
	shutil.rmtree(userdata, ignore_errors=True)

	expected = [re.compile(p) for p in settings.get('expect', [])]
	errors = ERROR_LINE.findall(text)
	unexpected = [e for e in errors if not any(p.search(e) for p in expected)]
	missing = [p.pattern for p in expected if not any(p.search(e) for e in errors)]
	problems = []
	if timed_out:
		problems.append('timed out after %ds' % timeout)
	elif code not in (0, 2):
		# 0: game over, 2: quit before the game ended. 1 is a startup failure
		# or a crash caught by the crash handler, negative a fatal signal.
		problems.append('exit code %d' % code)
	elif QUIT_LINE not in text:
		problems.append('exited before frame %d' % frames)
	if unexpected:
		problems.append('%d unexpected error(s): %s' % (len(unexpected), unexpected[0]))
	if missing:
		problems.append('expected error not logged: %s' % missing[0])
	if problems:
		return False, '; '.join(problems), seconds, text
	note = '%d frames' % frames
	if errors:
		note += ', %d expected error(s)' % len(errors)
	return True, note, seconds, text


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	names = sys.argv[2:] or sorted(e for e in os.listdir(TESTS) if e.endswith('.ocs'))
	todo = []
	for name in names:
		settings = SCENARIOS.get(name, {})
		if 'skip' in settings:
			print('%-28s skipped: %s' % (name, settings['skip']))
		else:
			todo.append((name, settings))
	start = time.time()
	failed = []
	# The runs are independent, so run them side by side.
	with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as pool:
		futures = {pool.submit(run, server, name, settings): name for name, settings in todo}
		for future in concurrent.futures.as_completed(futures):
			name = futures[future]
			ok, message, seconds, text = future.result()
			print('%-28s %s (%.1fs): %s' % (name, 'ok' if ok else 'FAILED', seconds, message), flush=True)
			if not ok:
				failed.append((name, text))
	for name, text in failed:
		print('\n===== %s: end of log =====\n%s' % (name, text[-3000:]))
	print('\n%d scenarios run, %d failed, %d skipped in %.0fs' % (len(todo), len(failed), len(names) - len(todo), time.time() - start))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
