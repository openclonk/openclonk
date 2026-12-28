#!/usr/bin/env python3
"""Compare the start positions of players in a network game with teams.

A dedicated host, a client with two players and a client without a player play
the TeamStart test scenario on localhost, see ci_network.py. The client
without a player is paused before some script players join, and goes on when all
of them play. Then it knows all these players already when it executes the first
join. (It is not paused on Windows.)

Everyone has to place the players at the same positions, and has to call
InitializePlayers in the same frame. The playback of the host's record has to
do the same.

usage: ci_start.py <build dir>
"""
import glob
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, WINDOWS, provide_data
from ci_network import DESYNC_LINES, LOBBY_SECONDS, TIMEOUT, Process, free_ports
from ci_savegame import ERROR_LINE, run_server

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'TeamStart.ocs')
END_FRAME = 300
# Two users, one helper, one player of the blue and two of the red team
PLAYERS = 6
STARTS = re.compile(r'TeamStart: (?:\S+ joined team|all players joined).*')


def create_player(c4group, folder, name):
	player = os.path.join(folder, name + '.ocp')
	os.mkdir(player)
	with open(os.path.join(player, 'Player.txt'), 'w') as f:
		f.write('[Player]\nName=%s\n' % name)
	subprocess.run([c4group, player, '-p'], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
	return player


def play(host, client, slow, users, refserver):
	"""Run the game, return a list of problems."""
	deadline = time.time() + TIMEOUT
	host.start(['--record', '--lobby=%d' % LOBBY_SECONDS, '--quit-after-frames=%d' % (END_FRAME + 1000), SCENARIO])
	if not host.wait_for('Awaiting participants', deadline):
		return ['host did not open the lobby']
	join = ['--join=127.0.0.1:%d' % refserver, '--quit-after-frames=%d' % END_FRAME]
	client.start(join + users)
	slow.start(join)
	if not slow.wait_for('TeamStart: ready', deadline):
		return ['slow: did not start the game']
	if not WINDOWS:
		slow.proc.send_signal(signal.SIGSTOP)
		paused = 'TeamStart: Blue joined' not in slow.text()
		played = host.wait_for('TeamStart: Red2 joined', deadline)
		slow.proc.send_signal(signal.SIGCONT)
		if not paused:
			return ['slow: was paused too late']
		if not played:
			return ['host: the players did not join']
	for p in (client, slow, host):
		p.wait(deadline)
	return []


def check(processes):
	problems = []
	starts = {}
	for p in processes:
		text = p.text()
		if p.timed_out:
			problems.append('%s: did not quit within %ds' % (p.name, TIMEOUT))
		errors = ERROR_LINE.findall(text) + [line for line in DESYNC_LINES if line in text]
		if errors:
			problems.append('%s: %d error(s), first: %s' % (p.name, len(errors), errors[0]))
		starts[p.name] = STARTS.findall(text)
		if len(starts[p.name]) != PLAYERS + 1:
			problems.append('%s: %d lines about players, expected %d' % (p.name, len(starts[p.name]), PLAYERS + 1))
	if any(lines != starts['host'] for lines in starts.values()):
		problems.append('the players did not start alike:')
		for name, lines in starts.items():
			problems += ['  %s: %s' % (name, line) for line in lines]
	return problems, starts['host']


def check_playback(server, host, starts):
	records = glob.glob(os.path.join(host.userdata, 'Records.ocf', '*.ocs'))
	if len(records) != 1:
		return ['%d records written' % len(records)]
	text = run_server(server, host.userdata, ['--quit-after-frames=%d' % END_FRAME, records[0]], 'playback')
	errors = ERROR_LINE.findall(text) + [line for line in DESYNC_LINES if line in text]
	if errors:
		return ['playback: %d error(s), first: %s' % (len(errors), errors[0])]
	if STARTS.findall(text) != starts:
		return ['the players did not start alike in the playback:'] + ['  ' + line for line in STARTS.findall(text)]
	return []


def main():
	build_dir = os.path.abspath(sys.argv[1])
	exe = '.exe' if WINDOWS else ''
	server = os.path.join(build_dir, 'openclonk-server' + exe)
	c4group = os.path.join(build_dir, 'c4group' + exe)
	provide_data(build_dir)
	start = time.time()
	root = tempfile.mkdtemp(prefix='oc-ci-start-')
	names = ['host', 'client', 'slow']
	ports = free_ports(2 * len(names) + 1)
	refserver = ports.pop()
	processes = [Process(server, c4group, root, name, ports[2 * i], ports[2 * i + 1], refserver, False)
	             for i, name in enumerate(names)]
	users = [create_player(c4group, processes[1].userdata, name) for name in ('Alice', 'Bob')]
	try:
		problems = play(*processes, users, refserver)
		if not problems:
			problems, starts = check(processes)
		if not problems:
			problems = check_playback(server, processes[0], starts)
	finally:
		for p in processes:
			p.kill()
	if problems:
		for p in processes:
			print('\n===== %s: end of console output =====\n%s' % (p.name, p.text()[-2000:]))
		print()
		print('\n'.join(problems))
		print('FAILED, logs in %s' % root)
	else:
		print('\n'.join(starts))
		print('ok')
		shutil.rmtree(root, ignore_errors=True)
	print('%.0fs' % (time.time() - start))
	sys.exit(1 if problems else 0)


if __name__ == '__main__':
	main()
