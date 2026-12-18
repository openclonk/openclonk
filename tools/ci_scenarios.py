#!/usr/bin/env python3
"""Smoke test: load every scenario in planet/Tests.ocf and simulate it.

Each scenario runs in the headless server with a local player for a fixed
number of frames (--quit-after-frames). A scenario fails if the server
crashes, hangs, exits before reaching the frame limit, or logs a script
error the scenario does not expect. Script assertions also fail the run.
Suites with an explicit summary must reach their success message.

Every scenario runs twice with the same seed. When the server quits it logs
a sync value, a hash of the values that network games compare to detect a
desync; both runs must end with the same sync value, otherwise the
simulation is not deterministic.

--digest-interval=N also compares subsystem fingerprints every N frames and
on the final frame. Re-run a failure with N=1 to locate the first differing tick.

--once runs every scenario only once, for slow builds such as the sanitizer
build in CI, where the comparison is not the point.

--write-values=<file> writes the sync value of every scenario to a file, so
that tools/ci_compare_values.py can compare them between platforms.

usage: ci_scenarios.py [--write-values=<file>] [--once] [--jobs=N] <build dir> [scenario name ...]
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data, test_jobs

TESTS = os.path.join(SRC, 'planet', 'Tests.ocf')
FRAMES = 5000
TIMEOUT = 180

# Per-scenario settings, scenarios not listed here use the defaults:
#   frames:  frame budget
#   timeout: seconds before the run counts as hung
#   expect: regexes for ERROR lines the scenario provokes on purpose
#   skip:    reason not to run it at all
#   unstable: reason why the sync value may differ between two runs; the
#            values are still printed, but a difference does not fail
SCENARIOS = {
	'Movement.ocs': {'success': 'All tests passed!'},
	'FileSystem.ocs': {'success': 'All tests passed!'},
	'LiquidContainer.ocs': {'success': 'All tests have passed!'},
	'ObjectInteractionMenu.ocs': {'success': 'All tests have passed!'},
	'Stackable.ocs': {'success': 'All tests have passed!'},
	# Benchmark rounds double the object count each time: stop after the
	# first rounds, later ones take minutes.
	'Benchmarks.ocs': {'frames': 700},
	# Objects.c refers to object numbers that do not exist (anymore).
	'ColorfulLights.ocs': {'expect': [r"'->': invalid target type nil"]},
	# Exists to test script error reporting: the syntax error must be logged.
	'ScriptError1.ocs': {'expect': [r"expected, but found identifier .*Script\.c:18:"]},
}

# Script errors (compile and runtime) and engine errors (LogFatal) are logged
# as "ERROR: ..." and "FATAL ERROR: ...". Assertion messages and sanitizer
# errors ("==pid==ERROR: AddressSanitizer: ...") go to stderr.
ERROR_LINE = re.compile(r'^(?:\[[\d:]+\] )?((?:FATAL )?ERROR: .*|.*Assertion.*failed.*|==\d+==ERROR: \w+Sanitizer.*)$', re.M)
ASSERTION_LINE = re.compile(
	r'^(?:\[[\d:]+\] )?(\[Fail\].*|>> Test \d+ failed\.|At least one test (?:has failed|failed or was skipped)!)$', re.M)
QUIT_LINE = 'Quitting after'
# "Quitting after 5000 frames, sync value 1a2b3c4d (Frm 5000 Ctrl ... Sct 12)"
SYNC_LINE = re.compile(r'Quitting after \d+ frames, sync value ([0-9a-f]+) \((.*)\)')
DIGEST_LINE = re.compile(r'StateDigest frame=(\d+) ((?:[a-z]+=[0-9a-f]{16} ?)+)$', re.M)


def checkpoints(text):
	return [(int(frame), dict(pair.split('=') for pair in fields.split()))
	        for frame, fields in DIGEST_LINE.findall(text)]


def first_difference(left, right):
	for (frame, a), (_, b) in zip(left, right):
		if a != b:
			return 'frame %d: %s' % (frame, ', '.join(
				'%s %s != %s' % (key, a[key], b[key]) for key in a if a[key] != b[key]))
	return None


def make_userdata():
	userdata = tempfile.mkdtemp(prefix='oc-ci-')
	with open(os.path.join(userdata, 'config.txt'), 'w') as f:
		path = os.path.join(userdata, '').replace('\\', '\\\\')
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
	# The engine packs the player file into the system temp directory under
	# its file name plus a number, and processes running side by side can
	# pick the same number (C4ControlJoinPlayer, MakeTempFilename). So every
	# process gets its own file name.
	player = os.path.join(userdata, 'Tester-%s.ocp' % os.path.basename(userdata))
	os.mkdir(player)
	with open(os.path.join(player, 'Player.txt'), 'w') as f:
		f.write('[Player]\nName=Tester\n')
	return userdata, player


def run(server, name, settings, interval=0):
	"""Run one scenario, return (ok, message, seconds, log, sync value, sync details)."""
	frames = settings.get('frames', FRAMES)
	timeout = settings.get('timeout', TIMEOUT) * TIMEOUT_SCALE
	userdata, player = make_userdata()
	log_path = os.path.join(userdata, 'server.log')
	args = [server, '--unthrottled', '--config=' + os.path.join(userdata, 'config.txt'),
	        '--language=US', '--seed=1', '--quit-after-frames=%d' % frames,
	        os.path.join(TESTS, name)]
	# Most test scenarios only start their tests once a player joins.
	if interval:
		args.insert(1, '--state-digest=%d' % interval)
	args.append(player)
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
	keep_log(log_path, 'scenario-' + os.path.basename(name))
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
	assertion = ASSERTION_LINE.search(text)
	if assertion:
		problems.append(assertion.group(1))
	elif settings.get('success') and settings['success'] not in text:
		problems.append('missing test summary: ' + settings['success'])
	if unexpected:
		problems.append('%d unexpected error(s): %s' % (len(unexpected), unexpected[0]))
	if missing:
		problems.append('expected error not logged: %s' % missing[0])
	sync = SYNC_LINE.search(text)
	value, details = (sync.group(1), sync.group(2)) if sync else (None, None)
	if not value:
		problems.append('missing final sync value')
	if interval:
		trace = checkpoints(text)
		if [frame for frame, _ in trace] != [*range(interval, frames, interval), frames]:
			problems.append('missing or out-of-order state digest checkpoints')
		elif any(set(fields) != {'objects', 'motion', 'players', 'terrain', 'rng', 'lifecycle'} for _, fields in trace):
			problems.append('incomplete state digest')
	if problems:
		return False, '; '.join(problems), seconds, text, value, details
	note = '%d frames' % frames
	if errors:
		note += ', %d expected error(s)' % len(errors)
	return True, note, seconds, text, value, details


def main():
	parser = argparse.ArgumentParser(description='Run every test scenario twice and compare the sync values.')
	parser.add_argument('--write-values', metavar='FILE', help='write "scenario sync value" lines to FILE')
	parser.add_argument('--digest-interval', type=int, default=0, metavar='N',
	                    help='compare subsystem digests every N frames and at the final frame')
	parser.add_argument('--once', action='store_true', help='run every scenario only once, without comparing sync values (for slow builds)')
	parser.add_argument('--jobs', type=int, default=os.cpu_count() or 2, help='number of servers to run at the same time')
	parser.add_argument('build_dir')
	parser.add_argument('scenarios', nargs='*')
	options = parser.parse_args()
	if options.jobs < 1:
		parser.error('--jobs must be positive')
	if options.digest_interval < 0:
		parser.error('--digest-interval must be non-negative')
	build_dir = os.path.abspath(options.build_dir)
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	names = options.scenarios or sorted(e for e in os.listdir(TESTS) if e.endswith('.ocs'))
	todo = []
	for name in names:
		settings = SCENARIOS.get(name, {})
		if 'skip' in settings:
			print('%-28s skipped: %s' % (name, settings['skip']))
		else:
			todo.append((name, settings))
	start = time.time()
	failed = []
	values = {}
	# The runs are independent, so run them side by side. Both runs of a
	# scenario are submitted one after the other, so that they finish at
	# about the same time and the result can be printed right away.
	with concurrent.futures.ThreadPoolExecutor(test_jobs(options.jobs)) as pool:
		futures = {}
		for name, settings in todo:
			runs = [pool.submit(run, server, name, settings, options.digest_interval) for _ in range(1 if options.once else 2)]
			for future in runs:
				futures[future] = (name, settings, runs)
		done = set()
		for future in concurrent.futures.as_completed(futures):
			name, settings, runs = futures[future]
			if name in done or not all(f.done() for f in runs):
				continue
			done.add(name)
			results = [f.result() for f in runs]
			(ok1, message1, seconds1, text1, value1, details1), (ok2, message2, seconds2, text2, value2, details2) = results[0], results[-1]
			seconds = max(seconds1, seconds2)
			if not ok1 or not ok2:
				which, message, text = (1, message1, text1) if not ok1 else (2, message2, text2)
				print('%-28s FAILED (%.1fs): run %d: %s' % (name, seconds, which, message), flush=True)
				failed.append((name, text))
				values[name] = 'failed'
				continue
			trace = checkpoints(text1) if options.digest_interval else []
			difference = first_difference(trace, checkpoints(text2)) if trace else None
			if difference or value1 != value2:
				comparison = ('first differing checkpoint at %s' % difference if difference else
				              'run 1: %s (%s)\n%30srun 2: %s (%s)' % (value1, details1, '', value2, details2))
				if 'unstable' in settings:
					print('%-28s ok (%.1fs): known unstable: %s; %s' % (name, seconds, settings['unstable'], comparison), flush=True)
				else:
					print('%-28s FAILED (%.1fs): %s' % (name, seconds, comparison), flush=True)
					failed.append((name, None))
				values[name] = 'unstable'
				continue
			values[name] = value1
			for frame, fields in trace:
				for key, digest in fields.items():
					values['%s@%d/%s' % (name, frame, key)] = digest
			print('%-28s ok (%.1fs): %s, sync value %s (%s)' % (name, seconds, message1, value1, details1), flush=True)
	for name, text in failed:
		if text is not None:
			print('\n===== %s: end of log =====\n%s' % (name, text[-3000:]))
	if options.write_values:
		with open(options.write_values, 'w') as f:
			for name in sorted(values):
				f.write('%s %s\n' % (name, values[name]))
	print('\n%d scenarios run %s, %d failed, %d skipped in %.0fs' % (len(todo), 'once' if options.once else 'twice', len(failed), len(names) - len(todo), time.time() - start))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
