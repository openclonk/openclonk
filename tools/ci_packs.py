#!/usr/bin/env python3
"""Check that the game runs from packed data like it does from the planet folder.

Packs every group of the planet folder like the release builds do (on macOS
with the script that fills the app), compares the names and contents of all
files with the planet folder, and runs the ProfileSlice test scenario from the
packs. The checksums must be the ones of the unpacked game data. A second run
has every other pack in the old group format, like an installation where
somebody added older packs. Finally, a pack that is cut off must be reported.

usage: ci_packs.py <build dir> seed:length:checksum [...]
"""
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

from ci_checksum import SRC, WINDOWS, play, run

PLANET = os.path.join(SRC, 'planet')


def pack(c4group, group, target, option='-tz'):
	source = os.path.join(PLANET, group)
	if sys.platform == 'darwin' and option == '-tz':
		args = [os.path.join(SRC, 'tools', 'osx_pack_gamedata.sh'), c4group, source, os.path.dirname(target)]
	else:
		args = [c4group, source, option, target]
	subprocess.run(args, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def folder_contents(folder):
	contents = {}
	for path, _, files in os.walk(folder):
		for name in files:
			full = os.path.join(path, name)
			with open(full, 'rb') as f:
				contents[os.path.relpath(full, folder).replace(os.sep, '/')] = f.read()
	return contents


def compare(what, expected, actual):
	"""Print the differences of two {name: bytes}, return whether there are none."""
	different = sorted(name for name in expected.keys() | actual.keys() if expected.get(name) != actual.get(name))
	print('%s: %d files - %s' % (what, len(actual), 'DIFFERENT: ' + ', '.join(different[:10]) if different else 'ok'))
	return not different


def main():
	build_dir = os.path.abspath(sys.argv[1])
	exe = '.exe' if WINDOWS else ''
	c4group = os.path.join(build_dir, 'c4group' + exe)
	specs = [tuple(int(x) for x in spec.split(':')) for spec in sys.argv[2:]]
	groups = sorted(name for name in os.listdir(PLANET) if name.endswith(('.ocd', '.ocf', '.ocg')))
	ok = True
	with tempfile.TemporaryDirectory(prefix='oc-ci-packs-', ignore_cleanup_errors=True) as root:
		folders = [os.path.join(root, name) for name in ('packed', 'mixed')]
		for folder in folders:
			os.mkdir(folder)
		for i, group in enumerate(groups):
			packed, mixed = (os.path.join(folder, group) for folder in folders)
			pack(c4group, group, packed)
			source = folder_contents(os.path.join(PLANET, group))
			with zipfile.ZipFile(packed) as archive:
				ok &= compare(group, source, {name: archive.read(name) for name in archive.namelist()})
			if i % 2:
				pack(c4group, group, mixed, '-t')
			else:
				shutil.copyfile(packed, mixed)

		# The Windows installer unpacks the music with c4group.
		music = os.path.join(root, 'Music.ocg')
		shutil.copyfile(os.path.join(folders[0], 'Music.ocg'), music)
		subprocess.run([c4group, music, '-u'], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
		ok &= compare('Music.ocg unpacked by c4group', folder_contents(os.path.join(PLANET, 'Music.ocg')), folder_contents(music))

		server = os.path.join(build_dir, 'openclonk-server' + exe)
		cases = [(folder, spec) for folder in folders for spec in specs]
		with concurrent.futures.ThreadPoolExecutor(3) as pool:
			checksums = list(pool.map(lambda case: run(server, *case[1][:2], data=case[0]), cases))
		for (folder, (seed, length, expected)), checksum in zip(cases, checksums):
			ok &= checksum == expected
			print('%s, seed %d, length %d: checksum %s, expected %d - %s' % (os.path.basename(folder), seed, length,
			      checksum, expected, 'ok' if checksum == expected else 'MISMATCH'))

		# Without its directory at the end, a ZIP file cannot be opened.
		objects = os.path.join(folders[0], 'Objects.ocd')
		os.truncate(objects, os.path.getsize(objects) // 2)
		log = play(server, 1, 1, data=folders[0])
		reported = 'FATAL ERROR' in log and 'ProfileSlice: start' not in log
		print('cut off Objects.ocd: ' + ('reported' if reported else 'NOT REPORTED\n' + log[-3000:]))
		ok &= reported
	sys.exit(0 if ok else 1)


if __name__ == '__main__':
	main()
