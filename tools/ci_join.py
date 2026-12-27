#!/usr/bin/env python3
"""Let several clients join a running network game at the same time.

A dedicated host and two clients play the RuntimeJoin test scenario on
localhost, see ci_network.py. Then more clients join:

- One client while the host cannot save the game, because its temp folder is
  missing. The host has to remove it and to let the next clients join.
- Four clients that start together, so most of them connect while the game
  still waits to be synchronized for the first one. One of the four is killed
  as soon as it is connected.

One synchronization has to serve all of them. The joining clients load the
state that was saved during the first one, so if the running game synchronized
again right away, they would miss that and go out of sync.

All other clients play to the same frame and must end with the same sync
values.

usage: ci_join.py <build dir>
"""
import os
import re
import shutil
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data
from ci_network import DESYNC_LINES, LOBBY_SECONDS, TIMEOUT, Process, free_ports
from ci_savegame import ERROR_LINE, SYNC_VALUES

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'RuntimeJoin.ocs')
SYNCHRONIZATION = re.compile(r'Network: Synchronization \(Frame (\d+)\)')
# Leaves 50 seconds for loading the game. When both clients have joined, the
# rest runs faster.
END_FRAME = 2000


def start_process(process, args):
	# Saving and loading a game uses fixed file names in the temp folder. The
	# joining clients do that at the same time.
	tmp = os.path.join(process.userdata, 'tmp')
	os.mkdir(tmp)
	os.environ['TMPDIR'] = tmp
	process.start(args)


def wait_for_log(process, line, deadline):
	"""Wait for a line that is not printed to the console."""
	while time.time() < deadline:
		if line in process.text(process.full_log_path):
			return True
		time.sleep(0.01)
	return False


def check(host, clients):
	problems = []
	values = {}
	for p in [host] + clients:
		text = p.text()
		if p.timed_out:
			problems.append('%s: did not quit within %ds' % (p.name, TIMEOUT))
		errors = ERROR_LINE.findall(text) + [line for line in DESYNC_LINES if line in text]
		if errors:
			problems.append('%s: %d error(s), first: %s' % (p.name, len(errors), errors[0]))
		if p in clients:
			match = SYNC_VALUES.search(text)
			values[p.name] = match.group(1) if match else None
	if len(set(values.values())) > 1 or None in values.values():
		problems.append('sync values: %s' % ', '.join('%s: %s' % item for item in values.items()))
	# The host synchronizes once when the game starts.
	frames = SYNCHRONIZATION.findall(host.text(host.full_log_path))[1:]
	if len(set(frames)) != len(frames):
		problems.append('synchronized more than once in the same frame: %s' % ', '.join(frames))
	return problems, frames


def main():
	build_dir = os.path.abspath(sys.argv[1])
	exe = '.exe' if WINDOWS else ''
	server = os.path.join(build_dir, 'openclonk-server' + exe)
	c4group = os.path.join(build_dir, 'c4group' + exe)
	provide_data(build_dir)
	start = time.time()
	root = tempfile.mkdtemp(prefix='oc-ci-join-')
	names = ['host', 'client1', 'client2', 'joiner1', 'joiner2', 'joiner3', 'dropped', 'refused']
	ports = free_ports(2 * len(names) + 1)
	refserver = ports.pop()
	processes = [Process(server, c4group, root, name, ports[2 * i], ports[2 * i + 1], refserver, name != 'host')
	             for i, name in enumerate(names)]
	host, clients, joiners = processes[0], processes[1:6], processes[3:7]
	dropped, refused = processes[6:]
	problems = []
	try:
		deadline = time.time() + TIMEOUT
		start_process(host, ['--lobby=%d' % LOBBY_SECONDS, '--runtimejoin', '--seed=42',
		                     '--quit-after-frames=%d' % (END_FRAME + 1000), SCENARIO])
		join = ['--unthrottled', '--join=127.0.0.1:%d' % refserver, '--quit-after-frames=%d' % END_FRAME]
		if not host.wait_for('Awaiting participants', deadline):
			problems.append('host did not open the lobby')
		else:
			for p in clients[:2]:
				start_process(p, join)
			if not host.wait_for('RuntimeJoin: waiting for clients', deadline):
				problems.append('host did not start the game')
			else:
				host_tmp = os.path.join(host.userdata, 'tmp')
				os.rename(host_tmp, host_tmp + '-away')
				start_process(refused, join)
				if not wait_for_log(host, 'Client refused removed', deadline):
					problems.append('host did not remove the client it could not save the game for')
				refused.kill()
				os.rename(host_tmp + '-away', host_tmp)
				for p in joiners:
					start_process(p, join)
				if not wait_for_log(host, 'Client dropped connected', deadline):
					problems.append('client to be killed did not connect')
				dropped.kill()
				for p in clients + [host]:
					p.wait(deadline)
				new_problems, frames = check(host, clients)
				problems += new_problems
	finally:
		for p in processes:
			p.kill()
			keep_log(p.log_path, 'join-' + p.name)
	if problems:
		for p in processes:
			if p.proc:
				print('\n===== %s: end of OpenClonk.log =====\n%s' % (p.name, p.text(p.full_log_path)[-4000:]))
		print()
		for problem in problems:
			print(problem)
		print('FAILED, logs in %s' % root)
	else:
		print('three clients joined, game synchronized in frame %s' % ', '.join(frames))
		print('ok')
		shutil.rmtree(root, ignore_errors=True)
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if problems else 0)


if __name__ == '__main__':
	main()
