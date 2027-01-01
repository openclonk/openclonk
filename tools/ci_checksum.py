#!/usr/bin/env python3
"""Run the ProfileSlice test scenario with fixed seeds and compare checksums.

The simulation is deterministic: the same seed and length give the same
checksum on every platform. A different checksum means a desync.

usage: ci_checksum.py <build dir> seed:length:checksum [...]
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

SRC = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WINDOWS = os.name == 'nt'
# Slow builds (debug, sanitizers) set OC_TEST_TIMEOUT_SCALE to multiply the
# timeouts of all ci_*.py tests.
TIMEOUT_SCALE = float(os.environ.get('OC_TEST_TIMEOUT_SCALE', '1'))
# If set, every server log is copied there, e.g. to look for sanitizer
# reports in runs that passed.
LOG_DIR = os.environ.get('OC_TEST_LOG_DIR')


def keep_log(path, label):
	"""Copy a server log to OC_TEST_LOG_DIR, if set."""
	if not LOG_DIR or not os.path.exists(path):
		return
	os.makedirs(LOG_DIR, exist_ok=True)
	fd, copy = tempfile.mkstemp(prefix=re.sub(r'[^\w.-]', '_', label) + '-', suffix='.log', dir=LOG_DIR)
	os.close(fd)
	shutil.copyfile(path, copy)


def link(target, name):
	if os.path.lexists(name):
		return
	if WINDOWS:
		# junctions need no special privileges
		subprocess.run(['cmd', '/c', 'mklink', '/J', name, target], check=True, stdout=subprocess.DEVNULL)
	else:
		try:
			os.symlink(target, name)
		except FileExistsError:
			# another test run with the same build folder was faster
			pass


def provide_data(build_dir):
	# Unpacked game data next to the executable (macOS looks there), and the
	# planet folder itself (Linux and Windows look for that).
	# Packed data next to the executable, or installed like on Unix
	for data_dir in (build_dir, os.path.join(build_dir, '..', 'share', 'games', 'openclonk')):
		if os.path.exists(os.path.join(data_dir, 'System.ocg')):
			return
	planet = os.path.join(SRC, 'planet')
	for entry in os.listdir(planet):
		if re.search(r'\.oc[dgf]$', entry):
			link(os.path.join(planet, entry), os.path.join(build_dir, entry))
	link(planet, os.path.join(build_dir, 'planet'))


def play(server, seed, length, data=None, timeout=300):
	"""Run ProfileSlice until it is done or cannot be loaded, return the log.
	data: folder with the game data and the scenario, instead of the usual places."""
	userdata = tempfile.mkdtemp(prefix='oc-ci-')
	config = os.path.join(userdata, 'config.txt')
	with open(config, 'w') as f:
		path = os.path.join(userdata, '').replace('\\', '\\\\')
		f.write('[General]\nUserDataPath="%s"\nParticipants=""\n' % path)
	log_path = os.path.join(userdata, 'server.log')
	args = [server, '--unthrottled', '--config=' + config, '--language=US',
	        '--seed=%d' % seed, '--scenpar=Length=%d' % length,
	        os.path.join(data or os.path.join(SRC, 'planet'), 'Tests.ocf', 'ProfileSlice.ocs')]
	env = dict(os.environ, OC_SYSTEM_DATA_PATH=data) if data else None
	with open(log_path, 'w') as log:
		# The server quits when stdin closes, so keep a pipe open.
		proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, env=env)
		deadline = time.time() + timeout * TIMEOUT_SCALE
		text = ''
		while time.time() < deadline:
			time.sleep(1)
			with open(log_path, errors='replace') as f:
				text = f.read()
			if 'ProfileSlice: done' in text or 'FATAL ERROR' in text or proc.poll() is not None:
				break
		proc.kill()
		proc.wait()
	keep_log(log_path, 'checksum-%d-%d' % (seed, length))
	shutil.rmtree(userdata, ignore_errors=True)
	if time.time() >= deadline:
		text += '\n*** timed out after %ds' % (timeout * TIMEOUT_SCALE)
	return text


def run(*args, **kwargs):
	text = play(*args, **kwargs)
	match = re.search(r'ProfileSlice: checksum=(\d+)', text)
	if not match:
		print(text[-3000:])
	return int(match.group(1)) if match else None


def main():
	build_dir = os.path.abspath(sys.argv[1])
	server = os.path.join(build_dir, 'openclonk-server' + ('.exe' if WINDOWS else ''))
	provide_data(build_dir)
	specs = [tuple(int(x) for x in spec.split(':')) for spec in sys.argv[2:]]
	# The runs are independent, so run them side by side.
	with concurrent.futures.ThreadPoolExecutor(len(specs)) as pool:
		checksums = list(pool.map(lambda spec: run(server, spec[0], spec[1]), specs))
	failed = False
	for (seed, length, expected), checksum in zip(specs, checksums):
		ok = checksum == expected
		failed |= not ok
		print('seed %d, length %d: checksum %s, expected %d - %s' % (seed, length, checksum, expected, 'ok' if ok else 'MISMATCH'))
	sys.exit(1 if failed else 0)


if __name__ == '__main__':
	main()
