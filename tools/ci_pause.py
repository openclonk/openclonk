#!/usr/bin/env python3
"""Check that a paused game still runs its game ticks at the normal rate.

While the game is paused the simulation stands still, but the game tick keeps
running: it handles the network (a network game is also paused for a moment
whenever the clients synchronize, for example when somebody joins), the menus
and the debug control socket. The socket is used to count the ticks from
outside: it answers once per tick, so a client that waits for each answer
before it sends the next request gets one answer per tick.

Also checks that single steps advance the game by exactly the requested number
of frames, and that a resumed game does not make up for the time it was paused.

usage: ci_pause.py <build dir>
"""
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'Minimal.ocs')
TICK = 0.026
REQUESTS = 100
# This takes 2.6 seconds. A timer that loses time while paused needs far
# longer, so there is plenty of room for a busy machine.
MAX_SECONDS = 4 * REQUESTS * TICK * TIMEOUT_SCALE


class Control:
	def __init__(self, port, proc):
		deadline = time.time() + 120 * TIMEOUT_SCALE
		while True:
			try:
				self.sock = socket.create_connection(('127.0.0.1', port), timeout=120 * TIMEOUT_SCALE)
				break
			except OSError:
				if time.time() > deadline or proc.poll() is not None:
					raise
				time.sleep(0.1)
		self.file = self.sock.makefile('rw', newline='\n')

	def __call__(self, cmd, **args):
		self.file.write(json.dumps(dict(args, cmd=cmd)) + '\n')
		self.file.flush()
		answer = json.loads(self.file.readline())
		if not answer['ok']:
			raise RuntimeError('%s: %s' % (cmd, answer.get('error')))
		return answer


def check(ctl):
	problems = []
	while not ctl('status')['is_running']:
		time.sleep(0.1)
	status = ctl('status')
	if not status['paused']:
		return ['the game did not start paused']

	start = time.time()
	for _ in range(REQUESTS):
		answer = ctl('status')
	seconds = time.time() - start
	print('%d game ticks while paused: %.2fs (%.2fs at normal speed)' % (REQUESTS, seconds, REQUESTS * TICK))
	if seconds > MAX_SECONDS:
		problems.append('too few game ticks while paused')
	if answer['frame'] != status['frame']:
		problems.append('the paused game went from frame %d to %d' % (status['frame'], answer['frame']))

	for frames in (1, 1, 5):
		before = ctl('status')['frame']
		answer = ctl('step', frames=frames)
		if answer['frame'] != before + frames or not answer['paused']:
			problems.append('step %d from frame %d: %s' % (frames, before, answer))

	time.sleep(2)
	before = ctl('status')['frame']
	start = time.time()
	ctl('resume')
	for _ in range(10):
		frames = ctl('status')['frame'] - before
		# The timer may catch up a few ticks after a stall.
		if frames > (time.time() - start) / TICK + 4:
			problems.append('%d frames in %.3fs after the pause' % (frames, time.time() - start))
			break
	if frames < 1:
		problems.append('the game did not resume')
	return problems


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	with socket.socket() as s:
		s.bind(('127.0.0.1', 0))
		port = s.getsockname()[1]
	root = tempfile.mkdtemp(prefix='oc-ci-pause-')
	config = os.path.join(root, 'config.txt')
	with open(config, 'w') as f:
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % os.path.join(root, '').replace('\\', '\\\\'))
	log_path = os.path.join(root, 'log.txt')
	with open(log_path, 'w') as log:
		# The server quits when stdin closes, so keep a pipe open.
		proc = subprocess.Popen([server, '--config=' + config, '--language=US', '--nonetwork', '--seed=1',
		                         '--start-paused', '--control-socket=tcp:127.0.0.1:%d' % port, SCENARIO],
		                        stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		try:
			problems = check(Control(port, proc))
		except (OSError, RuntimeError, ValueError) as e:
			problems = ['control socket: %s' % e]
		finally:
			proc.kill()
			proc.wait()
	keep_log(log_path, 'pause')
	if problems:
		with open(log_path, errors='replace') as f:
			print(f.read()[-2000:])
		print('\n'.join(problems))
		print('FAILED, logs in %s' % root)
	else:
		print('ok')
		shutil.rmtree(root, ignore_errors=True)
	sys.exit(1 if problems else 0)


if __name__ == '__main__':
	main()
