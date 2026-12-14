#!/usr/bin/env python3
"""Run serial fixed-work benchmarks with seed 1. Timings are in milliseconds."""
import argparse
import json
from pathlib import Path
import re
from statistics import median

from ci_scenarios import SRC, WINDOWS, provide_data, run


def measure(server):
	times = {}
	signatures = {}
	for scenario, frames in [('ProfileSlice.ocs', 1850), (str(Path(SRC, 'tools', 'EngineBenchmark.ocs')), 5)]:
		ok, message, _, text, sync, _ = run(server, scenario, {'frames': frames})
		if not ok:
			raise SystemExit(f'{scenario}: {message}\n{text[-2000:]}')
		signatures[Path(scenario).name] = sync
		if scenario == 'ProfileSlice.ocs':
			for key, pattern in [('initialization', r'Game initialization ms=(\d+)'),
			                     ('simulation', r'ProfileSlice: total frames=1800 ms=(\d+)'),
			                     ('checksum', r'ProfileSlice: checksum=(\d+)')]:
				match = re.search(pattern, text)
				if not match:
					raise SystemExit(f'Missing ProfileSlice {key}')
				if key == 'checksum':
					signatures[key] = match[1]
				else:
					times[key] = int(match[1])
		else:
			for name, expected in [('script', ' result=27176'), ('terrain', ''),
			                       ('queries', ' hits=385840'), ('removal', ' remaining=0')]:
				match = re.search(r'EngineBenchmark: ' + name + r' ms=(\d+)' + expected + '$', text, re.M)
				if not match:
					raise SystemExit(f'Missing or unexpected benchmark result for {name}\n{text[-1000:]}')
				times[name] = int(match[1])
	return times, signatures


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('build', type=Path)
	parser.add_argument('--runs', type=int, default=5)
	parser.add_argument('--output', type=Path, help='save raw samples and medians as JSON')
	args = parser.parse_args()
	if args.runs < 1:
		parser.error('--runs must be positive')
	build = args.build.resolve()
	provide_data(str(build))
	server = str(build / ('openclonk-server.exe' if WINDOWS else 'openclonk-server'))
	_, reference = measure(server)  # discard warmup
	samples = []
	for _ in range(args.runs):
		times, signatures = measure(server)
		if signatures != reference:
			raise SystemExit(f'Workload changed: {signatures} != {reference}')
		samples.append(times)
	medians = {key: median(row[key] for row in samples) for key in samples[0]}
	print(f'Medians in ms ({args.runs} runs after warmup)')
	for key, value in medians.items():
		print(f'{key:16} {value:8}')
	if args.output:
		args.output.write_text(json.dumps(dict(seed=1, signatures=reference, samples_ms=samples,
		                                      median_ms=medians), indent=2) + '\n')


if __name__ == '__main__':
	main()
