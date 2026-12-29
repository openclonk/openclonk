#!/usr/bin/env python3
"""Let a client join while the host saves the game for another one.

A dedicated host and two clients play a small scenario on localhost, see
ci_network.py. Then two clients join. The host adds a client to the game when
its first packet arrives, but the connection is only accepted when the client
has answered, one round trip later. The second client is still in between when
the host has synchronized and saved the game for the first one. Nothing can be
sent to it yet, so it has to get the game as soon as its connection is there.
It would wait forever otherwise.

The two clients connect through a proxy that holds back what the host sends,
so this does not depend on timing.

In the end, all clients must have the same sync values.

usage: ci_overlap_join.py <build dir>
"""
import os
import shutil
import socket
import sys
import tempfile
import threading
import time

from ci_checksum import WINDOWS, keep_log, provide_data
from ci_network import DESYNC_LINES, LOBBY_SECONDS, TIMEOUT, Process, free_ports
from ci_savegame import ERROR_LINE, SYNC_VALUES

# Leaves about a minute for loading the game. When both clients have joined,
# the rest runs faster.
END_FRAME = 2500
# A connection that is not accepted is closed after 10 seconds.
HANDSHAKE_SECONDS = 9

FILES = {
	'Scenario.txt': '''[Head]
Title=Overlapping join
NoInitialize=1

[Definitions]
LocalOnly=1

[Landscape]
MapWidth=10,0,10,10
MapHeight=10,0,10,10
MapZoom=10
''',
	'Script.c': '''static joined;

func Initialize()
{
	Log("OverlapJoin: start");
}

func InitializePlayer(int player)
{
	Random(100);
	if (++joined == 4)
	{
		Log("OverlapJoin: all clients joined at frame %d", FrameCounter());
		SetGameSpeed(200);
	}
}
''',
	# The engine does not start a game without definitions.
	'Dummy.ocd/DefCore.txt': '''[DefCore]
id=OverlapJoinDummy
Version=8,0
Category=C4D_StaticBack
Width=1
Height=1
Offset=0,0
''',
}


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


def start_process(process, args):
	# Saving and loading a game uses fixed file names in the temp folder.
	tmp = os.path.join(process.userdata, 'tmp')
	os.mkdir(tmp)
	os.environ['TMPDIR'] = tmp
	process.start(args)


def wait_for_log(process, line, deadline, count=1):
	"""Wait for a line that may not be printed to the console."""
	while time.time() < deadline:
		if process.text(process.full_log_path).count(line) >= count:
			return True
		time.sleep(0.02)
	return False


def join_overlapping(host, first, second, released, join, deadline):
	"""Start both clients. Returns a problem or None."""
	for p in (first, second):
		start_process(p, join[p.name])
	for p in (first, second):
		if not wait_for_log(host, 'Client %s connected.' % p.name, deadline):
			return '%s did not connect' % p.name
	handshake_deadline = time.time() + HANDSHAKE_SECONDS
	released[first.name].set()
	# The host synchronized once when the game started.
	if not wait_for_log(host, 'Network: Synchronization (Frame ', handshake_deadline, 2):
		return 'host did not synchronize the game for %s in time' % first.name
	if 'client %s connected (' % second.name in host.text(host.full_log_path):
		return 'the proxy did not hold back %s' % second.name
	released[second.name].set()
	for p in (first, second):
		if not host.wait_for('Client %s activated' % p.name, min(deadline, time.time() + 60)):
			return '%s connected, but did not get into the game' % p.name
	return None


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
	return problems


def main():
	build_dir = os.path.abspath(sys.argv[1])
	exe = '.exe' if WINDOWS else ''
	server = os.path.join(build_dir, 'openclonk-server' + exe)
	c4group = os.path.join(build_dir, 'c4group' + exe)
	provide_data(build_dir)
	start = time.time()
	root = tempfile.mkdtemp(prefix='oc-ci-overlap-')
	scenario = os.path.join(root, 'OverlapJoin.ocs')
	for name, text in FILES.items():
		path = os.path.join(scenario, *name.split('/'))
		os.makedirs(os.path.dirname(path), exist_ok=True)
		with open(path, 'w') as f:
			f.write(text)
	names = ['host', 'client1', 'client2', 'first', 'second']
	ports = free_ports(2 * len(names) + 5)
	refserver, *proxy_ports = ports[2 * len(names):]
	host_port = ports[0]
	processes = [Process(server, c4group, root, name, ports[2 * i], ports[2 * i + 1], refserver, name != 'host')
	             for i, name in enumerate(names)]
	host, clients = processes[0], processes[1:]
	released, join = {}, {}
	for i, p in enumerate(clients[2:]):
		# Only TCP goes through the proxy. The port of the host in the
		# reference is replaced by the one of the proxy.
		p.args.append('--udpport=0')
		tcp_proxy, ref_proxy = proxy_ports[2 * i:2 * i + 2]
		released[p.name] = threading.Event()
		serve(tcp_proxy, host_port, released=released[p.name])
		serve(ref_proxy, refserver, replace=(b'%d' % host_port, b'%d' % tcp_proxy))
		join[p.name] = ['--unthrottled', '--join=127.0.0.1:%d' % ref_proxy, '--quit-after-frames=%d' % END_FRAME]
	problems = []
	try:
		deadline = time.time() + TIMEOUT
		start_process(host, ['--lobby=%d' % LOBBY_SECONDS, '--runtimejoin', '--seed=42',
		                     '--quit-after-frames=%d' % (END_FRAME + 1000), scenario])
		if not host.wait_for('Awaiting participants', deadline):
			problems.append('host did not open the lobby')
		else:
			for p in clients[:2]:
				start_process(p, ['--unthrottled', '--join=127.0.0.1:%d' % refserver,
				                  '--quit-after-frames=%d' % END_FRAME])
			if not host.wait_for('OverlapJoin: start', deadline):
				problems.append('host did not start the game')
			else:
				problem = join_overlapping(host, clients[2], clients[3], released, join, deadline)
				if problem:
					problems.append(problem)
				else:
					for p in clients + [host]:
						p.wait(deadline)
					problems += check(host, clients)
	finally:
		for p in processes:
			p.kill()
			keep_log(p.log_path, 'overlap-join-' + p.name)
	if problems:
		for p in processes:
			if p.proc:
				print('\n===== %s: end of OpenClonk.log =====\n%s' % (p.name, p.text(p.full_log_path)[-4000:]))
		print()
		for problem in problems:
			print(problem)
		print('FAILED, logs in %s' % root)
	else:
		print('both clients joined')
		print('ok')
		shutil.rmtree(root, ignore_errors=True)
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if problems else 0)


if __name__ == '__main__':
	main()
