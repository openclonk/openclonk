#!/usr/bin/env python3
"""Summarize an xctrace Time Profiler recording (e.g. from tools/profile_slice.sh).

Prints the functions with the most self time (time spent in the function
itself) and inclusive time (time spent in it or anything it calls), as a
percentage of all samples.

Usage: tools/profile_slice_report.py path/to/slice.trace [--top N] [--callers NAME]

--callers NAME  also list which functions call NAME (substring match on the
                function name) and how much time is spent below each caller
"""

import argparse
import collections
import subprocess
import sys
import xml.etree.ElementTree as ET


def export(trace):
	xpath = '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]'
	return subprocess.run(
		["xctrace", "export", "--input", trace, "--xpath", xpath],
		check=True, capture_output=True).stdout


def parse(xml_bytes, process_name):
	"""Yield one list of function names (leaf first) per sample of the given process.

	xctrace deduplicates repeated values: the first occurrence carries an
	id attribute, later ones are empty elements with a ref to that id.
	"""
	by_id = {}

	def resolve(el):
		if el is None:
			return None
		if "ref" in el.attrib:
			return by_id.get(el.attrib["ref"])
		return el

	def remember(el):
		for sub in el.iter():
			if "id" in sub.attrib:
				by_id[sub.attrib["id"]] = sub

	root = ET.fromstring(xml_bytes)
	for row in root.iter("row"):
		remember(row)
		process = resolve(row.find("process"))
		if process is None or process_name not in process.attrib.get("fmt", ""):
			continue
		bt = resolve(row.find("tagged-backtrace"))
		if bt is None:
			bt = resolve(row.find("backtrace"))
		if bt is None:
			continue
		stack = []
		for fr in bt.iter("frame"):
			fr = resolve(fr)
			if fr is not None:
				stack.append(fr.attrib.get("name", "?"))
		yield stack


def main():
	ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	ap.add_argument("trace")
	ap.add_argument("--top", type=int, default=30)
	ap.add_argument("--process", default="openclonk-server")
	ap.add_argument("--callers", metavar="NAME", action="append", default=[])
	args = ap.parse_args()

	self_time = collections.Counter()
	incl_time = collections.Counter()
	callers = {name: collections.Counter() for name in args.callers}
	total = 0
	for stack in parse(export(args.trace), args.process):
		if not stack:
			continue
		total += 1
		self_time[stack[0]] += 1
		for name in set(stack):
			incl_time[name] += 1
		for wanted, counter in callers.items():
			# outermost frame matching, so recursion is counted once
			for i in range(len(stack) - 1, -1, -1):
				if wanted in stack[i]:
					counter[stack[i + 1] if i + 1 < len(stack) else "(root)"] += 1
					break
	if not total:
		sys.exit("No samples found")

	def show(title, counter):
		print(f"\n{title} ({total} samples)")
		for name, n in counter.most_common(args.top):
			print(f"{100.0 * n / total:6.2f}%  {name[:150]}")

	show("Self time", self_time)
	show("Inclusive time", incl_time)
	for wanted, counter in callers.items():
		show(f"Callers of {wanted}", counter)


if __name__ == "__main__":
	main()
