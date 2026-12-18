#!/usr/bin/env python3
"""Compare the scenario sync values of several platforms.

Each file is written by ci_scenarios.py --write-values and holds lines of
"<scenario> <sync value>" and optionally "<scenario>@<frame>/<subsystem> <digest>".
The platform name is the file name without directory, "sync-values-" prefix and extension. Fails if a scenario has
different sync values on two platforms or is missing on one of them.
Scenarios that failed or were not reproducible on a platform (values
"failed" and "unstable") are listed but not compared; the platform's own job
reports them.

usage: ci_compare_values.py <values file> <values file> [...]
"""
import os
import sys


def read(path):
	values = {}
	with open(path) as f:
		for line in f:
			if line.strip():
				name, value = line.split()
				values[name] = value
	return values


def platform_name(path):
	name = os.path.splitext(os.path.basename(path))[0]
	return name[len('sync-values-'):] if name.startswith('sync-values-') else name


def main():
	paths = sys.argv[1:]
	if len(paths) < 2:
		sys.exit(__doc__.strip())
	missing = [p for p in paths if not os.path.exists(p)]
	if missing:
		# the job of that platform failed before it ran the scenarios
		sys.exit('No sync values: %s' % ', '.join(missing))
	platforms = [platform_name(p) for p in paths]
	values = [read(p) for p in paths]

	def order(key):
		name, _, checkpoint = key.partition('@')
		return name, int(checkpoint.partition('/')[0] or 0), checkpoint

	scenarios = sorted(set().union(*values), key=order)
	width = max([len('scenario')] + [len(s) for s in scenarios])
	columns = [max(len(p), 10) for p in platforms]
	print('%-*s  %s' % (width, 'scenario', '  '.join('%-*s' % (c, p) for c, p in zip(columns, platforms))))
	differ = []
	for scenario in scenarios:
		row = [v.get(scenario, 'missing') for v in values]
		compared = set(r for r in row if r not in ('unstable', 'failed'))
		if len(compared) > 1:
			differ.append(scenario)
			status = 'DIFFERENT'
		elif len(compared) < len(set(row)):
			status = 'not compared'
		else:
			status = ''
		if '@' in scenario and not status:
			continue
		print('%-*s  %s  %s' % (width, scenario, '  '.join('%-*s' % (c, r) for c, r in zip(columns, row)), status))
	print()
	if differ:
		print('%d of %d checks differ between platforms: %s' % (len(differ), len(scenarios), ', '.join(differ)))
		sys.exit(1)
	print('All %d checks have the same values on %s' % (len(scenarios), ', '.join(platforms)))


if __name__ == '__main__':
	main()
