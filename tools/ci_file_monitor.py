#!/usr/bin/env python3
"""Check that the editor reloads object definitions when their files change.

Runs a scenario with a few definitions of its own in the headless server in
editor mode, changes their scripts in different ways and waits until the
running game uses the new version.

usage: ci_file_monitor.py <build dir>
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import TIMEOUT_SCALE, WINDOWS, keep_log, provide_data
from oc_ctl import pick_free_tcp_port, send_command

TIMEOUT = 120 * TIMEOUT_SCALE
RELOAD_TIMEOUT = 20 * TIMEOUT_SCALE
# Names of different length, to have paths of different length
DEFINITIONS = ['Mon', 'MonitorTest', 'MonitorTestWithALongName']


class Game:
	def __init__(self, server, directory):
		self.scenario = os.path.join(directory, 'FileMonitor.ocs')
		self.log = os.path.join(directory, 'server.log')
		self.endpoint = 'tcp:127.0.0.1:%d' % pick_free_tcp_port()
		self.version = 0
		os.mkdir(self.scenario)
		with open(os.path.join(self.scenario, 'Scenario.txt'), 'w') as f:
			# Without the other definitions, reloading is much faster
			f.write('[Head]\nTitle=FileMonitor\n[Definitions]\nLocalOnly=true\n')
		for name in DEFINITIONS:
			os.mkdir(self.path(name))
			with open(self.path(name, 'DefCore.txt'), 'w') as f:
				f.write('[DefCore]\nid=%s\nVersion=8,0\nCategory=C4D_StaticBack\n' % name)
			self.save(name)
		config = os.path.join(directory, 'config.txt')
		with open(config, 'w') as f:
			f.write('[Developer]\nAutoFileReload=1\n[General]\nUserDataPath="%s"\nParticipants=""\n' % os.path.join(directory, '').replace('\\', '\\\\'))
		with open(self.log, 'w') as log:
			# The server quits when stdin closes, so keep a pipe open.
			self.process = subprocess.Popen(
				[server, '--editor', '--nonetwork', '--config=' + config, '--language=US', '--seed=1',
				 '--control-socket=' + self.endpoint, self.scenario],
				stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT)
		deadline = time.time() + TIMEOUT
		while True:
			try:
				if send_command(self.endpoint, {'cmd': 'status'}, TIMEOUT).get('is_running'):
					break
			except OSError:
				pass
			if self.process.poll() is not None or time.time() > deadline:
				raise RuntimeError('the game did not start')
			time.sleep(0.1)

	def path(self, name, *file):
		return os.path.join(self.scenario, name + '.ocd', *file)

	def save(self, name, file='Script.c'):
		self.version += 1
		with open(self.path(name, file), 'w') as f:
			f.write('public func Version() { return %d; }\n' % self.version)
		return self.version

	def save_by_rename(self, name):
		version = self.save(name, 'Script.c.tmp')
		os.replace(self.path(name, 'Script.c.tmp'), self.path(name, 'Script.c'))
		return version

	def expect(self, what, name, version):
		deadline = time.time() + RELOAD_TIMEOUT
		while True:
			answer = send_command(self.endpoint, {'cmd': 'eval', 'code': '%s->Version()' % name}, TIMEOUT)
			if answer.get('ok') and answer['value'] == version:
				return
			if time.time() > deadline:
				raise RuntimeError('%s: %s was not reloaded: %s instead of version %d' % (what, name, answer, version))
			time.sleep(0.05)


def test(game):
	for i in range(3):
		for name in DEFINITIONS:
			game.expect('save %d' % (i + 1), name, game.save(name))
	for i in range(3):
		for name in DEFINITIONS:
			game.expect('save by renaming %d' % (i + 1), name, game.save_by_rename(name))
	name = DEFINITIONS[0]
	os.remove(game.path(name, 'Script.c'))
	game.expect('delete and create', name, game.save(name))
	for i in range(3):
		# All folders at the same time, so that several events are read at once
		versions = {}
		for j in range(10):
			versions.update({name: game.save(name) for name in DEFINITIONS})
		for name, version in versions.items():
			game.expect('many saves %d' % (i + 1), name, version)


def main():
	if len(sys.argv) != 2:
		sys.exit(__doc__)
	build_dir = os.path.abspath(sys.argv[1])
	provide_data(build_dir)
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	directory = tempfile.mkdtemp(prefix='oc-ci-')
	game = None
	try:
		game = Game(server, directory)
		test(game)
		game.process.stdin.close()  # quits the server
		if game.process.wait(TIMEOUT) not in (0, 2):
			raise RuntimeError('exit code %d' % game.process.returncode)
		print('ok: changed definitions reloaded')
	except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
		print('FAILED: %s' % error)
		log = os.path.join(directory, 'server.log')
		if os.path.exists(log):
			with open(log, errors='replace') as f:
				print('===== end of log =====\n' + f.read()[-3000:])
		sys.exit(1)
	finally:
		if game and game.process.poll() is None:
			game.process.kill()
			game.process.wait()
		keep_log(os.path.join(directory, 'server.log'), 'file-monitor')
		shutil.rmtree(directory, ignore_errors=True)


if __name__ == '__main__':
	main()
