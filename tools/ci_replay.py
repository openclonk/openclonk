#!/usr/bin/env python3
"""Record the ProfileSlice test scenario and check that playback matches.

1. A full run with --record. Playing the record back in a second server
   process must reach the same ProfileSlice checksum. During playback the
   engine compares the sync checks stored in the record every 100 frames
   with its own state and logs "Synchronization loss" on a mismatch.
2. A short run that also writes a DebugRec into the record
   (--debugrecwrite=), which logs every random number, script call, object
   movement and more. Playback with --debugrecread= compares each of these
   events and logs "Playback error" at the first difference. The DebugRec
   grows by about 0.3 MB per frame, so this run is kept short.

usage: ci_replay.py <build dir>
"""
import concurrent.futures
import glob
import os
import shutil
import sys
import time

from ci_checksum import WINDOWS, provide_data, test_jobs
from ci_savegame import ERROR_LINE, SCENARIO, checksum, end_frame, make_userdata, run_server

SEED = 42
LENGTH = 1
DEBUGREC_FRAMES = 300

# Logged during playback when the game differs from the record.
DESYNC_LINES = ['Synchronization loss', 'Playback error']


def check_log(label, text):
	"""Return a problem for the first error or desync line in a log."""
	errors = ERROR_LINE.findall(text) + [line for line in DESYNC_LINES if line in text]
	if not errors:
		return []
	return ['%s: %d error(s), first: %s' % (label, len(errors), errors[0])]


def record_and_play(server, record_args, play_args, frames, check):
	"""Record a game and play it back, return (ok, message, logs)."""
	userdata = make_userdata()
	try:
		recording = run_server(server, userdata, ['--seed=%d' % SEED, '--scenpar=Length=%d' % LENGTH,
		                                          '--quit-after-frames=%d' % frames, '--record'] + record_args + [SCENARIO], 'recording')
		logs = [('recording', recording)]
		records = glob.glob(os.path.join(userdata, 'Records.ocf', '*.ocs'))
		if len(records) != 1:
			return False, '%d records written' % len(records), logs
		# Playback takes seed and scenario parameters from the record. A few
		# extra frames let it reach the end of a record that ends early.
		playback = run_server(server, userdata, ['--quit-after-frames=%d' % (frames + 10)] + play_args + [records[0]], 'playback')
		logs.append(('playback', playback))
		problems = check_log('recording', recording) + check_log('playback', playback)
		message = check(recording, playback, problems)
		return not problems, '; '.join(problems) or message, logs
	finally:
		shutil.rmtree(userdata, ignore_errors=True)


def check_checksums(recording, playback, problems):
	expected, actual = checksum(recording), checksum(playback)
	if expected is None or actual is None:
		problems.append('no checksum')
	elif expected != actual:
		problems.append('checksum %d in playback, %d when recording' % (actual, expected))
	return 'checksum %s' % expected


def check_debugrec(recording, playback, problems):
	if 'DebugRec end: All in sync' not in playback:
		problems.append('playback did not reach the end of the DebugRec')
	return 'all in sync'


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	cases = [
		('record and playback, %d frames' % end_frame(LENGTH),
		 [], [], end_frame(LENGTH), check_checksums),
		('DebugRec, %d frames' % DEBUGREC_FRAMES,
		 ['--debugrecwrite='], ['--debugrecread='], DEBUGREC_FRAMES, check_debugrec),
	]
	start = time.time()
	# The cases are independent, so run them side by side.
	with concurrent.futures.ThreadPoolExecutor(test_jobs(len(cases))) as pool:
		results = list(pool.map(lambda case: record_and_play(server, *case[1:]), cases))
	failed = False
	for (name, *_), (ok, message, logs) in zip(cases, results):
		print('%s: %s - %s' % (name, message, 'ok' if ok else 'FAILED'))
		if not ok:
			failed = True
			for label, text in logs:
				print('\n===== %s: end of log =====\n%s' % (label, text[-3000:]))
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
