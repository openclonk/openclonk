#!/usr/bin/env python3
"""Check static archives in foundation-to-engine order for reverse references.

Use the linker symbols, including references in archive members that no
executable currently pulls in. Executable-provided services such as logging
are intentionally outside the three archives.
"""
import argparse
from pathlib import Path
import subprocess


def symbols(tool, archive, msvc):
	args = ['/dump', '/nologo', '/symbols'] if msvc else ['-g', '-P']
	defined, required = set(), set()
	with subprocess.Popen([tool, *args, archive], stdout=subprocess.PIPE) as proc:
		for line in proc.stdout:
			if msvc:
				info, sep, symbol = line.partition(b' | ')
				if not sep or b'External ' not in info:
					continue
				name = symbol.split()[0]
				undefined = b'UNDEF' in info
			else:
				fields = line.split()
				if len(fields) < 2:
					continue
				name, kind = fields[:2]
				undefined = kind == b'U'
				if not undefined and kind not in (b'T', b'D', b'B', b'R', b'S', b'V', b'W'):
					continue
			(required if undefined else defined).add(name)
		if proc.wait() or not defined or not required:
			raise SystemExit(f'Could not read symbols from {archive}')
	return defined, required


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--msvc', action='store_true', help='use link.exe /dump instead of nm')
	parser.add_argument('tool')
	parser.add_argument('archives', type=Path, nargs='+')
	args = parser.parse_args()
	available = set()
	unresolved = {}
	errors = []
	for archive in args.archives:
		defined, required = symbols(args.tool, archive, args.msvc)
		for lower, missing in unresolved.items():
			for name in sorted(missing & defined):
				errors.append(f'{lower} -> {archive.name}: {name.decode(errors="replace")}')
		available.update(defined)
		unresolved[archive.name] = required - available
	if errors:
		raise SystemExit('Reverse library references:\n' + '\n'.join(errors))


if __name__ == '__main__':
	main()
