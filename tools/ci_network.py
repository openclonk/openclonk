#!/usr/bin/env python3
"""Play the ProfileSlice test scenario as a network game on localhost.

A dedicated host and several clients run as separate headless server
processes and talk over TCP/UDP on localhost:

- three clients join in the lobby, each with a player, and the game starts
  for all of them when the lobby countdown ends,
- one of them leaves in the middle of the game (--quit-after-frames),
- one more client joins the running game (runtime join: the host saves a
  dynamic savegame and sends it to the client together with the other
  resources) and plays on to the end.

The host and every client that stays to the end must log the same
ProfileSlice checksum, none may log a desync ("Synchronization loss") or
another error, and all processes must shut down by themselves.

The checksum differs from the one of a single player run (ci_checksum.py):
the joining players and the synchronization for the runtime join change the
random numbers. Which client joins first, and at which frame the runtime
join happens, depends on timing, so the checksum also differs between runs.
The meaningful comparison is between the processes of the same game.

The dedicated server needs at least two clients to start a game and stops
when fewer than two are left, so the game needs three clients in the lobby
for one of them to leave. Player files are packed with c4group, which is
built next to the server.

The host runs slower than the clients (--scenpar=Speed=), otherwise the
runtime joiner could never catch up with the game and get activated.
Loading the game takes the joiner several seconds, more on a busy machine,
and the other clients quit at a fixed frame, so the scenario runs its last
phase slowly until the joiner's player has joined (--scenpar=WaitForJoin).

Then a second, short game: one client is stopped for a while and has to stay
in the game, another one is killed and has to be removed soon. Its TCP
connections close, but UDP stays silent, and everybody else waits until the
host gives it up (after 30 seconds if it had to wait for the ping timeout).

The test must not use the internet: no masterserver or league signup, no
netpuncher, no LAN discovery. All ports are picked at random among
the free ones.

Every process tells the others only its loopback address
(Network.LoopbackOnly), so the network interfaces of the machine do not
matter. With OC_NETWORK_ALL_ADDRESSES=1 they announce all their addresses
like in a normal game, and the clients connect to the host over all of
them at once: a test of multi-homed hosts.

usage: ci_network.py <build dir>
"""
import os
import random
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

from ci_checksum import TIMEOUT_SCALE, WINDOWS, keep_log, provide_data
from ci_savegame import ERROR_LINE, SCENARIO, checksum

SEED = 42
LENGTH = 1
GAME_FRAMES = 5 * 360 * LENGTH
# Frames per second of the host. A client that joins the running game first
# catches up with it, and is only activated (gets to play) once it has. It
# could not catch up with a host that runs as fast as it can itself. 1800
# frames at this speed give the runtime join about 12 seconds, and if that
# is not enough, the last 460 frames run slowly until the joiner's player
# joined (WaitForJoin, about 30 more seconds, longer on slow builds).
HOST_SPEED = 150
WAIT_FOR_JOIN_SPEED = max(2, round(15 / TIMEOUT_SCALE))
# Clients quit shortly after the game is over, the leaving client in the
# middle of it.
END_FRAME = GAME_FRAMES + 100
LEAVE_FRAME = GAME_FRAMES // 2
# The host follows the clients: the dedicated server stops by itself when
# fewer than two clients are left. Its own limit is only a fallback.
HOST_END_FRAME = END_FRAME + 1000
# Seconds the lobby waits for the clients before the game starts. The clients
# have to start, query the reference, connect and send their player files in
# this time, which takes a few seconds on a slow CI runner.
LOBBY_SECONDS = int(10 * TIMEOUT_SCALE)
TIMEOUT = 120 * TIMEOUT_SCALE
# Seconds a client is stopped, and until a killed one must be removed: far
# below the ping timeout of 30 seconds, far above what it takes (about 1.5).
STOP_SECONDS = 5
CRASH_REMOVE_SECONDS = 15

DESYNC_LINES = ['Synchronization loss']
SHUTDOWN_LINE = 'Engine shut down.'


def free_ports(count):
	"""Return a run of free TCP and UDP ports."""
	for _ in range(100):
		# The engine stores ports as 16 bit signed integers.
		base = random.randrange(20000, 32000)
		ports = list(range(base, base + count))
		try:
			for port in ports:
				for kind in (socket.SOCK_STREAM, socket.SOCK_DGRAM):
					with socket.socket(socket.AF_INET, kind) as s:
						s.bind(('', port))
		except OSError:
			continue
		return ports
	raise RuntimeError('no free ports found')


class Process:
	def __init__(self, server, c4group, root, name, tcp, udp, refserver, with_player):
		self.name = name
		self.userdata = os.path.join(root, name)
		os.mkdir(self.userdata)
		self.config = os.path.join(self.userdata, 'config.txt')
		path = os.path.join(self.userdata, '').replace('\\', '\\\\')
		loopback_only = 0 if os.environ.get('OC_NETWORK_ALL_ADDRESSES') == '1' else 1
		with open(self.config, 'w') as f:
			f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
			# Stay off the internet and the local network: no signup,
			# netpuncher or LAN discovery. Every process tells the
			# others only its loopback address: the network interfaces of
			# CI runners (Docker bridges and the like) must not matter.
			f.write('[Network]\nNick="%s"\nMasterServerSignUp=0\nLeagueServerSignUp=0\n'
			        'PuncherAddress=""\nPortDiscovery=-1\nPortRefServer=%d\n'
			        'LoopbackOnly=%d\n' % (name, refserver, loopback_only))
		self.args = [server, '--config=' + self.config, '--language=US', '--nosignup',
		             '--tcpport=%d' % tcp, '--udpport=%d' % udp]
		if with_player:
			player = os.path.join(self.userdata, 'Player%s.ocp' % name.capitalize())
			os.mkdir(player)
			with open(os.path.join(player, 'Player.txt'), 'w') as f:
				f.write('[Player]\nName=Player%s\n' % name.capitalize())
			subprocess.run([c4group, player, '-p'], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
			self.player = player
		else:
			self.player = None
		self.log_path = os.path.join(self.userdata, 'log.txt')
		# Has the network details that are not printed to the console.
		self.full_log_path = os.path.join(self.userdata, 'OpenClonk.log')
		# Thread stacks of a process that hung, see dump_stacks.
		self.stacks_path = os.path.join(self.userdata, 'stacks.txt')
		self.proc = None
		self.log = None
		self.timed_out = False

	def start(self, args):
		args = self.args + args + ([self.player] if self.player else [])
		self.log = open(self.log_path, 'w')
		# The server quits when stdin closes (except on Windows), so keep a
		# pipe open.
		self.proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=self.log, stderr=subprocess.STDOUT)

	def text(self, path=None):
		try:
			with open(path or self.log_path, errors='replace') as f:
				return f.read()
		except OSError:
			return ''

	def wait_for(self, line, deadline):
		"""Wait until a line is logged. False if the process failed first."""
		while time.time() < deadline:
			text = self.text()
			if line in text:
				return True
			# A server that failed to start does not always quit.
			if self.proc.poll() is not None or 'FATAL ERROR' in text:
				return False
			time.sleep(0.2)
		return False

	def wait(self, deadline):
		try:
			self.proc.wait(timeout=max(deadline - time.time(), 0))
		except subprocess.TimeoutExpired:
			self.timed_out = True
			self.dump_stacks()
			self.kill()

	def dump_stacks(self):
		"""Write the thread stacks of the hanging process to stacks.txt.

		Tells a deadlock (threads blocked on a lock) from a stall (the main
		loop idles, waiting for something that never comes). Uses whatever
		debugger the system has and gives up quietly if there is none.
		"""
		pid = str(self.proc.pid)
		if sys.platform == 'darwin':
			tools = [['/usr/bin/sample', pid, '3', '-file', self.stacks_path],
			         ['lldb', '-p', pid, '--batch', '-o', 'thread backtrace all']]
		elif sys.platform.startswith('linux'):
			gdb = ['gdb', '-p', pid, '-batch', '-ex', 'thread apply all bt']
			# Ubuntu only lets a process trace its descendants
			# (kernel.yama.ptrace_scope=1); CI runners have sudo.
			tools = [gdb, ['sudo', '-n'] + gdb, ['eu-stack', '-p', pid]]
		else:
			# Windows has no debugger installed by default.
			tools = []
		report = []
		for tool in tools:
			try:
				result = subprocess.run(tool, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
				                        stderr=subprocess.STDOUT, timeout=60, errors='replace')
			except (OSError, subprocess.SubprocessError) as e:
				report.append('%s: %s' % (tool[0], e))
				continue
			# sample writes to the file, the others to stdout.
			if os.path.exists(self.stacks_path):
				return
			# gdb may succeed without attaching, then it shows no frame.
			if result.returncode == 0 and '#0' in result.stdout:
				with open(self.stacks_path, 'w') as f:
					f.write(result.stdout)
				return
			report.append('%s failed (%d): %s' % (' '.join(tool), result.returncode, result.stdout[-500:]))
		with open(self.stacks_path, 'w') as f:
			f.write('no thread stacks: %s\n' % ('; '.join(report) or 'no debugger for this platform'))

	def kill(self):
		if self.proc and self.proc.poll() is None:
			self.proc.kill()
			self.proc.wait()
		if self.proc and self.proc.stdin:
			self.proc.stdin.close()
		if self.log:
			self.log.close()
			self.log = None


def check(processes, host, lobby, leaver, joiner):
	problems = []
	texts = {p.name: p.text() for p in processes}
	for p in processes:
		text = texts[p.name]
		if p.timed_out:
			problems.append('%s: did not quit within %ds' % (p.name, TIMEOUT))
		elif p.proc.returncode not in (0, 2):
			# 0: game over, 2: quit before the game ended, anything else is
			# a startup failure or a crash.
			problems.append('%s: exit code %d' % (p.name, p.proc.returncode))
		elif SHUTDOWN_LINE not in text:
			problems.append('%s: no clean shutdown' % p.name)
		errors = ERROR_LINE.findall(text) + [line for line in DESYNC_LINES if line in text]
		if errors:
			problems.append('%s: %d error(s), first: %s' % (p.name, len(errors), errors[0]))
	# The lobby clients take part from the start, the runtime joiner does not.
	for p in lobby:
		if 'ProfileSlice: start' not in texts[p.name]:
			problems.append('%s: did not start the game with the host' % p.name)
	if 'ProfileSlice: start' in texts[joiner.name]:
		problems.append('%s: joined in the lobby, not at runtime' % joiner.name)
	elif 'Local client %s activated' % joiner.name not in texts[joiner.name]:
		problems.append('%s: joined the running game, but was never activated' % joiner.name)
	if 'Quitting after %d frames' % LEAVE_FRAME not in texts[leaver.name]:
		problems.append('%s: did not leave at frame %d' % (leaver.name, LEAVE_FRAME))
	# Everyone who stayed must have reached the same state.
	stayed = [host, joiner] + [p for p in lobby if p is not leaver]
	sums = {p.name: checksum(texts[p.name]) for p in stayed}
	if None in sums.values():
		problems.append('no checksum from %s' % ', '.join(n for n, s in sums.items() if s is None))
	elif len(set(sums.values())) > 1:
		problems.append('checksums differ: %s' % ', '.join('%s %d' % item for item in sums.items()))
	return problems, sums


def crash_game(host, clients, refserver):
	"""Play until everyone is in, stop one client for a while, kill another."""
	stopped, killed = clients[0], clients[-1]
	deadline = time.time() + TIMEOUT
	removed = 'Client %s removed'
	try:
		host.start(['--lobby=%d' % LOBBY_SECONDS, '--seed=%d' % SEED,
		            '--scenpar=Length=50', '--scenpar=Speed=36', SCENARIO])
		if not host.wait_for('Awaiting participants', deadline):
			return ['host did not open the lobby']
		for p in clients:
			p.start(['--join=127.0.0.1:%d' % refserver])
		if not all(p.wait_for('ProfileSlice: start', deadline) for p in [host] + clients):
			return ['crash game did not start']
		time.sleep(3)
		if not WINDOWS:
			stopped.proc.send_signal(signal.SIGSTOP)
			time.sleep(STOP_SECONDS)
			stopped.proc.send_signal(signal.SIGCONT)
			time.sleep(3)
		if ' removed (' in host.text():
			return ['a client was removed before one was killed']
		start = time.time()
		killed.proc.kill()
		if not host.wait_for(removed % killed.name, start + CRASH_REMOVE_SECONDS):
			return ['%s was not removed within %ds after it was killed' % (killed.name, CRASH_REMOVE_SECONDS)]
		print('killed %s was removed after %.1fs' % (killed.name, time.time() - start))
		time.sleep(2)
		if removed % stopped.name in host.text() or host.proc.poll() is not None:
			return ['the game did not go on after a client was killed']
		return []
	finally:
		for p in [host] + clients:
			p.kill()
			keep_log(p.log_path, 'network-crash-' + p.name)


def main():
	build_dir = os.path.abspath(sys.argv[1])
	exe = '.exe' if WINDOWS else ''
	server = os.path.join(build_dir, 'openclonk-server' + exe)
	c4group = os.path.join(build_dir, 'c4group' + exe)
	provide_data(build_dir)
	start = time.time()
	root = tempfile.mkdtemp(prefix='oc-ci-net-')
	names = ['host', 'client1', 'client2', 'client3', 'joiner']
	ports = free_ports(2 * len(names) + 1)
	refserver = ports.pop()
	processes = [Process(server, c4group, root, name, ports[2 * i], ports[2 * i + 1], refserver, name != 'host')
	             for i, name in enumerate(names)]
	host, lobby, joiner = processes[0], processes[1:4], processes[4]
	leaver = lobby[-1]
	problems = []
	try:
		deadline = time.time() + TIMEOUT
		host.start(['--lobby=%d' % LOBBY_SECONDS, '--runtimejoin', '--seed=%d' % SEED,
		            '--scenpar=Length=%d' % LENGTH, '--scenpar=Speed=%d' % HOST_SPEED,
		            '--scenpar=WaitForJoin=%d' % WAIT_FOR_JOIN_SPEED,
		            '--quit-after-frames=%d' % HOST_END_FRAME, SCENARIO])
		if not host.wait_for('Awaiting participants', deadline):
			problems.append('host did not open the lobby')
		else:
			# The clients run as fast as they can. The joiner has to: game
			# speed is not part of the savegame it gets.
			join = ['--unthrottled', '--join=127.0.0.1:%d' % refserver]
			for p in lobby:
				p.start(join + ['--quit-after-frames=%d' % (LEAVE_FRAME if p is leaver else END_FRAME)])
			# Join as soon as the game runs.
			if not host.wait_for('ProfileSlice: start', deadline):
				problems.append('host did not start the game')
			else:
				joiner.start(join + ['--quit-after-frames=%d' % END_FRAME])
		if not problems:
			for p in processes:
				p.wait(deadline)
			problems, sums = check(processes, host, lobby, leaver, joiner)
	finally:
		for p in processes:
			p.kill()
			keep_log(p.log_path, 'network-' + p.name)
	if not problems:
		names = ['crashhost', 'stopped', 'player', 'killed']
		ports = free_ports(2 * len(names) + 1)
		refserver = ports.pop()
		crash = [Process(server, c4group, root, name, ports[2 * i], ports[2 * i + 1], refserver, name != 'crashhost')
		         for i, name in enumerate(names)]
		problems = crash_game(crash[0], crash[1:], refserver)
		if problems:
			processes = crash
	if problems:
		for p in processes:
			if p.proc:
				print('\n===== %s: end of console output =====\n%s' % (p.name, p.text()[-2000:]))
				print('\n===== %s: end of OpenClonk.log =====\n%s' % (p.name, p.text(p.full_log_path)[-4000:]))
				if p.timed_out:
					print('\n===== %s: thread stacks before it was killed =====\n%s' % (p.name, p.text(p.stacks_path)[:20000]))
		print()
		for problem in problems:
			print(problem)
		print('FAILED, logs in %s' % root)
		# CI uploads this folder: all logs and configs of every process
		artifacts = os.environ.get('OC_TEST_ARTIFACT_DIR')
		if artifacts:
			for folder, _, files in os.walk(root):
				for name in files:
					if name.endswith(('.log', '.txt')):
						target = os.path.join(artifacts, os.path.relpath(folder, root))
						os.makedirs(target, exist_ok=True)
						shutil.copy(os.path.join(folder, name), target)
			print('logs copied to %s' % artifacts)
	else:
		print('host and %d clients: checksum %d' % (len(sums) - 1, sums[host.name]))
		print('%s left at frame %d, %s joined the running game' % (leaver.name, LEAVE_FRAME, joiner.name))
		print('ok')
		shutil.rmtree(root, ignore_errors=True)
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if problems else 0)


if __name__ == '__main__':
	main()
