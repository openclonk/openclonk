#!/usr/bin/env python3
"""Check that a savegame resumes exactly where the game was saved.

Runs the ProfileSlice test scenario with --save-at-frame=N:path, which
synchronizes the game at frame N, saves it and lets the run continue to the
end. A second server process then loads that savegame and plays it to the
end. Both runs must log the same ProfileSlice checksum, otherwise some
state was lost or changed by saving and loading.

The save is made at a synchronization point because savegames do not store
the state of the synchronized random number generator: loading a game
reseeds it, and so does the synchronization before saving. The resumed game
is started with the same --seed as the original one.

usage: ci_savegame.py <build dir> [seed:length:frame ...]
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'ProfileSlice.ocs')
TIMEOUT = 300 * TIMEOUT_SCALE
# The server keeps running after the game is over, so every run is ended
# with --quit-after-frames. That shuts the engine down properly, which
# finishes records, unlike killing the process.

# Seed, length and save frame. With length 1 each of the five phases takes
# 360 frames: frame 1000 is in the liquids phase, frame 1500 in the
# explosions phase with burning objects.
CASES = [(42, 1, 1000), (7, 1, 1500)]

ERROR_LINE = re.compile(r'^(?:\[[\d:]+\] )?((?:FATAL )?ERROR: .*|.*Assertion.*failed.*|==\d+==ERROR: \w+Sanitizer.*)$', re.M)
CHECKSUM = re.compile(r'ProfileSlice: checksum=(\d+)')


def make_userdata():
	userdata = tempfile.mkdtemp(prefix='oc-ci-')
	with open(os.path.join(userdata, 'config.txt'), 'w') as f:
		path = os.path.join(userdata, '').replace('\\', '\\\\')
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
	return userdata


def end_frame(length):
	"""A frame shortly after ProfileSlice has ended the game."""
	# Five phases of 360 frames each per unit of length.
	return 5 * 360 * length + 100


def run_server(server, userdata, args, name, timeout=TIMEOUT):
	"""Run the server until it quits (pass --quit-after-frames), return its log."""
	log_path = os.path.join(userdata, name + '.log')
	args = [server, '--unthrottled', '--config=' + os.path.join(userdata, 'config.txt'), '--language=US'] + args
	with open(log_path, 'w') as log:
		# The server quits when stdin closes, so keep a pipe open.
		proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		try:
			proc.wait(timeout=timeout)
		except subprocess.TimeoutExpired:
			proc.kill()
			proc.wait()
			log.write('\n*** timed out after %ds\n' % timeout)
		proc.stdin.close()
	keep_log(log_path, name)
	with open(log_path, errors='replace') as f:
		return f.read()


def checksum(text):
	match = CHECKSUM.search(text)
	return int(match.group(1)) if match else None


def run(server, seed, length, frame):
	"""Save at the given frame and resume, return (ok, message, logs)."""
	userdata = make_userdata()
	try:
		save = os.path.join(userdata, 'Save.ocs')
		quit = '--quit-after-frames=%d' % end_frame(length)
		saving = run_server(server, userdata, ['--seed=%d' % seed, '--scenpar=Length=%d' % length, quit,
		                                       '--save-at-frame=%d:%s' % (frame, save), SCENARIO], 'saving')
		logs = [('saving run', saving)]
		problems = []
		if 'Saved game at frame %d' % frame not in saving:
			problems.append('no savegame written')
		else:
			# Same seed: loading reseeds the random number generator with it.
			resumed = run_server(server, userdata, ['--seed=%d' % seed, quit, save], 'resumed')
			logs.append(('resumed run', resumed))
			if 'Game resumed' not in resumed or 'ProfileSlice: start' in resumed:
				problems.append('savegame did not resume')
			expected, actual = checksum(saving), checksum(resumed)
			if expected is None or actual is None:
				problems.append('no checksum')
			elif expected != actual:
				problems.append('checksum %d after resuming, %d without' % (actual, expected))
			for label, text in logs:
				errors = ERROR_LINE.findall(text)
				if errors:
					problems.append('%s: %s' % (label, errors[0]))
		if problems:
			return False, '; '.join(problems), logs
		return True, 'checksum %d' % expected, logs
	finally:
		shutil.rmtree(userdata, ignore_errors=True)


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	cases = [tuple(int(x) for x in spec.split(':')) for spec in sys.argv[2:]] or CASES
	start = time.time()
	# The cases are independent, so run them side by side.
	with concurrent.futures.ThreadPoolExecutor(len(cases)) as pool:
		results = list(pool.map(lambda case: run(server, *case), cases))
	failed = False
	for (seed, length, frame), (ok, message, logs) in zip(cases, results):
		print('seed %d, length %d, saved at frame %d: %s - %s' % (seed, length, frame, message, 'ok' if ok else 'FAILED'))
		if not ok:
			failed = True
			for label, text in logs:
				print('\n===== %s: end of log =====\n%s' % (label, text[-3000:]))
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
