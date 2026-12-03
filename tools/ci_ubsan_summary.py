#!/usr/bin/env python3
"""Summarize the reports of UndefinedBehaviorSanitizer.

The sanitizer CI job runs the ci_*.py tests with OC_TEST_LOG_DIR=<dir>, so
that the log of every server process is kept there; UBSan writes its reports
to that log. (UBSAN_OPTIONS=log_path does not work when UBSan runs together
with ASan, and ASAN_OPTIONS=log_path would also take the ASan reports out of
the logs that the tests check.) This prints each distinct report (source
location and message) once, with the number of processes that hit it and the
first stack trace.

Undefined behaviour is only reported, not a failure, as long as there are
known sites (KNOWN BUG comments); pass --fail to exit with 1 on any report.

usage: ci_ubsan_summary.py [--fail] <log dir>
"""
import collections
import os
import re
import sys

# "/src/foo.cpp:12:3: runtime error: left shift of negative value -1"
REPORT = re.compile(r'^(\S+:\d+:\d+): runtime error: (.*)$')
FRAME = re.compile(r'^\s+#\d+ ')


def main():
	args = sys.argv[1:]
	fail = '--fail' in args
	args = [a for a in args if a != '--fail']
	if len(args) != 1:
		sys.exit(__doc__.strip())
	log_dir = args[0]
	files = sorted(os.listdir(log_dir)) if os.path.isdir(log_dir) else []
	count = collections.Counter()
	stacks = {}
	for name in files:
		seen = set()
		with open(os.path.join(log_dir, name), errors='replace') as f:
			lines = f.read().splitlines()
		for i, line in enumerate(lines):
			match = REPORT.match(line)
			if not match:
				continue
			# Paths relative to the working directory (the source directory in
			# CI), and the same report with different values ("left shift of
			# negative value -1") counts as one
			location = match.group(1)
			if os.path.isabs(location):
				location = os.path.relpath(location)
			key = (location, re.sub(r'-?\b\d+\b', 'N', re.sub(r'0x[0-9a-f]+', 'ADDR', match.group(2))))
			if key not in seen:
				seen.add(key)
				count[key] += 1
			if key not in stacks:
				stack = []
				for frame in lines[i + 1:]:
					if not FRAME.match(frame):
						break
					stack.append(frame)
				stacks[key] = stack[:8]
	if not count:
		print('No undefined behaviour reported in %d logs' % len(files))
		return
	print('%d distinct undefined behaviour report(s) in %d logs:\n' % (len(count), len(files)))
	for (location, message), processes in sorted(count.items()):
		print('%s: %s (in %d log%s)' % (location, message, processes, '' if processes == 1 else 's'))
		for frame in stacks[(location, message)]:
			print(frame)
		print()
	if fail:
		sys.exit(1)


if __name__ == '__main__':
	main()
