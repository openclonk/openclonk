#!/usr/bin/env python3
"""Check the definition list after reloading and losing definitions in a running game.

Runs a copy of the DefinitionList test scenario in the headless server and
changes the files of its definitions. After each reload the scenario has to
find the expected definitions in the expected order. Reloading a definition
that can no longer be loaded removes it; the engine must not find it again
under its old or its new ID.

usage: ci_reload.py <build dir>
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from ci_checksum import SRC, TIMEOUT_SCALE, WINDOWS, keep_log, provide_data
from oc_ctl import pick_free_tcp_port, send_command

SCENARIO = os.path.join(SRC, 'planet', 'Tests.ocf', 'DefinitionList.ocs')
TIMEOUT = 120 * TIMEOUT_SCALE


class Game:
	def __init__(self, server, directory):
		self.scenario = os.path.join(directory, 'DefinitionList.ocs')
		self.log = os.path.join(directory, 'server.log')
		self.endpoint = 'tcp:127.0.0.1:%d' % pick_free_tcp_port()
		shutil.copytree(SCENARIO, self.scenario)
		config = os.path.join(directory, 'config.txt')
		with open(config, 'w') as f:
			# Reload only on command, not when a file changes.
			f.write('[Developer]\nAutoFileReload=0\n[General]\nUserDataPath="%s"\nParticipants=""\n' % os.path.join(directory, '').replace('\\', '\\\\'))
		with open(self.log, 'w') as log:
			# The server quits when stdin closes, so keep a pipe open.
			self.process = subprocess.Popen(
				[server, '--nonetwork', '--config=' + config, '--language=US', '--seed=1',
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

	def check(self, values, count=None):
		"""Compare the definitions, return the number of all definitions."""
		answer = send_command(self.endpoint, {'cmd': 'eval', 'code': 'Scenario->CheckDefinitions(%s)' % values}, TIMEOUT)
		if not answer.get('ok') or (count and answer.get('value') != count):
			raise RuntimeError('expected %s definitions with %s: %s' % (count, values, answer))
		return answer['value']

	def reload(self, name, expected=True):
		answer = send_command(self.endpoint, {'cmd': 'reload', 'kind': 'def', 'target': name}, TIMEOUT)
		if answer.get('ok') != expected:
			raise RuntimeError('reloading %s: %s' % (name, answer))

	def edit(self, folder, key, value):
		path = os.path.join(self.scenario, folder, 'DefCore.txt')
		with open(path) as f:
			text = f.read()
		with open(path, 'w') as f:
			f.write(re.sub(r'(?m)^%s=.*$' % key, '%s=%s' % (key, value), text))

	def remove(self, folder, name):
		os.remove(os.path.join(self.scenario, folder, name))

	def write(self, folder, name, text):
		with open(os.path.join(self.scenario, folder, name), 'w') as f:
			f.write(text)


def test(game):
	count = game.check([770106, 770104, 770103, 770101])

	# A reloaded definition keeps its place.
	game.edit('3Second.ocd', 'Value', 770113)
	game.reload('DefListTest_Second')
	game.check([770106, 770104, 770113, 770101], count)

	# It is found by its new ID only.
	game.edit('4SecondFirst.ocd', 'id', 'DefListTest_Renamed')
	game.reload('DefListTest_First')
	game.reload('DefListTest_First', False)
	game.edit('4SecondFirst.ocd', 'Value', 770114)
	game.reload('DefListTest_Renamed')
	game.check([770106, 770114, 770113, 770101], count)

	# A definition that fails to load is removed.
	game.remove('3Second.ocd', 'DefCore.txt')
	game.reload('DefListTest_Second', False)
	game.check([770106, 770114, 770101], count - 1)
	game.reload('DefListTest_Second', False)

	# The same after its new ID was already read.
	game.edit('4SecondFirst.ocd', 'id', 'DefListTest_Broken')
	game.write('4SecondFirst.ocd', 'SolidMask.png', 'not an image')
	game.reload('DefListTest_Renamed', False)
	game.reload('DefListTest_Renamed', False)
	game.reload('DefListTest_Broken', False)
	game.check([770106, 770101], count - 2)

	# The remaining ones still work.
	game.edit('1Overload.ocd', 'Value', 770111)
	game.reload('Rock')
	game.check([770106, 770111], count - 2)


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
		print('ok: definitions reloaded, renamed and removed')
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
		keep_log(os.path.join(directory, 'server.log'), 'reload')
		shutil.rmtree(directory, ignore_errors=True)


if __name__ == '__main__':
	main()
