#!/usr/bin/env python3
"""Let clients join a running network game at nearly the same time.

A dedicated host and two clients play the RuntimeJoin test scenario on
localhost, see ci_network.py. More clients join in two separate games:

together: One client joins while the host cannot save the game, because its
  temp folder is missing. The host has to remove it. Then four clients start
  at once and one of them is killed as soon as it is connected. One
  synchronization has to serve all of them: they load the state saved during
  the first one, so a second one right away would put them out of sync.

overlapping: The host adds a client when its first packet arrives, but the
  connection is only accepted one round trip later. The second client is still
  in between when the host has saved the game for the first one. Nothing can
  be sent to it yet, so it has to get the game once its connection is there.
  Both connect through a proxy that holds back what the host sends, so this
  does not depend on timing. A third client joins normally afterwards.

All clients that stay must end with the same sync values.

usage: ci_join.py <build dir>
"""
import os
import re
import shutil
import socket
import sys
import tempfile
import threading
import time

from ci_checksum import SRC, WINDOWS, keep_log, provide_data
from ci_network import DESYNC_LINES, LOBBY_SECONDS, TIMEOUT, Process, free_ports
from ci_savegame import ERROR_LINE, SYNC_VALUES

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'RuntimeJoin.ocs')
SYNCHRONIZATION = re.compile(r'Network: Synchronization \(Frame (\d+)\)')
# Leaves about a minute for loading the game. The scenario runs faster once
# three clients have joined.
END_FRAME = 2500
# The host closes a connection that is not accepted within 10 seconds.
HANDSHAKE_SECONDS = 9


class TestFailure(Exception):
	pass


def require(condition, problem):
	if not condition:
		raise TestFailure(problem)


def start_process(process, args):
	# Saving and loading a game uses fixed file names in the temp folder. The
	# joining clients do that at the same time.
	tmp = os.path.join(process.userdata, 'tmp')
	os.mkdir(tmp)
	os.environ['TMPDIR'] = tmp
	process.start(args)


def wait_for_log(process, line, deadline, count=1):
	"""Wait for a line that is not printed to the console."""
	while time.time() < deadline:
		if process.text(process.full_log_path).count(line) >= count:
			return True
		time.sleep(0.01)
	return False


def join_args(refserver):
	return ['--unthrottled', '--join=127.0.0.1:%d' % refserver, '--quit-after-frames=%d' % END_FRAME]


def pump(source, target, released=None, replace=None):
	"""Forward data until one side closes, but not before released is set."""
	try:
		while True:
			data = source.recv(65536)
			if released:
				released.wait()
			if not data:
				break
			target.sendall(data.replace(*replace) if replace else data)
	except OSError:
		pass
	for s in (source, target):
		try:
			s.shutdown(socket.SHUT_RDWR)
		except OSError:
			pass


def serve(port, target_port, released=None, replace=None):
	"""Forward connections to another local port."""
	listener = socket.create_server(('127.0.0.1', port))

	def run():
		while True:
			client, _ = listener.accept()
			try:
				server = socket.create_connection(('127.0.0.1', target_port))
			except OSError:
				client.close()
				continue
			threading.Thread(target=pump, args=(client, server), daemon=True).start()
			threading.Thread(target=pump, args=(server, client, released, replace), daemon=True).start()

	threading.Thread(target=run, daemon=True).start()


def join_together(host, clients, refserver, deadline):
	"""Returns the clients that must still be in the game at the end."""
	refused, dropped = clients[:2]
	host_tmp = os.path.join(host.userdata, 'tmp')
	os.rename(host_tmp, host_tmp + '-away')
	start_process(refused, join_args(refserver))
	require(wait_for_log(host, 'Client refused removed', deadline),
	        'host did not remove the client it could not save the game for')
	refused.kill()
	os.rename(host_tmp + '-away', host_tmp)
	for p in clients[1:]:
		start_process(p, join_args(refserver))
	require(wait_for_log(host, 'Client dropped connected', deadline), 'client to be killed did not connect')
	dropped.kill()
	return clients[2:]


def join_overlapping(host, clients, refserver, deadline):
	"""Returns the clients that must still be in the game at the end."""
	first, second, last = clients
	released = {}
	for p in (first, second):
		# Only TCP goes through the proxy. The port of the host in the
		# reference is replaced by the one of the proxy.
		p.args.append('--udpport=0')
		tcp_proxy, ref_proxy = free_ports(2)
		released[p] = threading.Event()
		serve(tcp_proxy, host.tcp, released=released[p])
		serve(ref_proxy, refserver, replace=(b'%d' % host.tcp, b'%d' % tcp_proxy))
		start_process(p, join_args(ref_proxy))
	for p in (first, second):
		require(wait_for_log(host, 'Client %s connected.' % p.name, deadline), '%s did not connect' % p.name)
	handshake_deadline = time.time() + HANDSHAKE_SECONDS
	released[first].set()
	# The host synchronized once when the game started.
	require(wait_for_log(host, 'Network: Synchronization (Frame ', handshake_deadline, 2),
	        'host did not synchronize the game for first in time')
	require('client second connected (' not in host.text(host.full_log_path), 'the proxy did not hold back second')
	released[second].set()
	for p in (first, second):
		require(host.wait_for('Client %s activated' % p.name, min(deadline, time.time() + 60)),
		        '%s connected, but did not get into the game' % p.name)
	start_process(last, join_args(refserver))
	return clients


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
	return problems


def run_game(name, build_dir, joiners, join):
	"""Play one game in which clients join. Returns whether it passed."""
	exe = '.exe' if WINDOWS else ''
	server = os.path.join(build_dir, 'openclonk-server' + exe)
	c4group = os.path.join(build_dir, 'c4group' + exe)
	start = time.time()
	root = tempfile.mkdtemp(prefix='oc-ci-join-')
	names = ['host', 'client1', 'client2'] + joiners
	ports = free_ports(2 * len(names) + 1)
	refserver = ports.pop()
	processes = [Process(server, c4group, root, n, ports[2 * i], ports[2 * i + 1], refserver, n != 'host')
	             for i, n in enumerate(names)]
	host, players = processes[0], processes[1:3]
	host.tcp = ports[0]
	problems = []
	try:
		deadline = time.time() + TIMEOUT
		start_process(host, ['--lobby=%d' % LOBBY_SECONDS, '--runtimejoin', '--seed=42',
		                     '--quit-after-frames=%d' % (END_FRAME + 1000), SCENARIO])
		require(host.wait_for('Awaiting participants', deadline), 'host did not open the lobby')
		for p in players:
			start_process(p, join_args(refserver))
		require(host.wait_for('RuntimeJoin: waiting for clients', deadline), 'host did not start the game')
		staying = players + join(host, processes[3:], refserver, deadline)
		for p in staying + [host]:
			p.wait(deadline)
		problems = check(host, staying)
	except TestFailure as failure:
		problems = [str(failure)]
	finally:
		for p in processes:
			p.kill()
			keep_log(p.log_path, 'join-%s-%s' % (name, p.name))
	if problems:
		for p in processes:
			if p.proc:
				print('\n===== %s: end of OpenClonk.log =====\n%s' % (p.name, p.text(p.full_log_path)[-4000:]))
		print()
		for problem in problems:
			print(problem)
		print('%s: FAILED, logs in %s' % (name, root))
	else:
		print('%s: ok, %.0fs' % (name, time.time() - start))
		shutil.rmtree(root, ignore_errors=True)
	return not problems


def main():
	build_dir = os.path.abspath(sys.argv[1])
	provide_data(build_dir)
	passed = [
		run_game('together', build_dir, ['refused', 'dropped', 'joiner1', 'joiner2', 'joiner3'], join_together),
		run_game('overlapping', build_dir, ['first', 'second', 'last'], join_overlapping),
	]
	sys.exit(0 if all(passed) else 1)


if __name__ == '__main__':
	main()
