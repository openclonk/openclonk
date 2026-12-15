#!/usr/bin/env python3
"""Verify digest sensitivity and non-interference with headless simulation."""
from pathlib import Path
import sys
import tempfile

from ci_scenarios import WINDOWS, checkpoints, first_difference, provide_data, run


def main():
	build = Path(sys.argv[1]).resolve()
	provide_data(str(build))
	server = str(build / ('openclonk-server.exe' if WINDOWS else 'openclonk-server'))
	with tempfile.TemporaryDirectory() as root:
		scenario = Path(root, 'Digest.ocs')
		scenario.mkdir()
		scenario.joinpath('Scenario.txt').write_text(
			'[Head]\nTitle=Digest\nNoInitialize=true\n[Definitions]\nDefinition1=Objects.ocd\n')

		def sample(y, interval, inactive=False):
			scenario.joinpath('Script.c').write_text(
				'func Initialize() { ClearFreeRect(0, 0, 100, 100); var obj = CreateObject(Rock, 20, %d); %s }\n'
				% (y, 'obj->SetObjectStatus(C4OS_INACTIVE, false);' if inactive else ''))
			ok, message, _, text, sync, _ = run(server, str(scenario), {'frames': 5}, interval)
			if not ok:
				raise SystemExit(message + '\n' + text[-2000:])
			return sync, checkpoints(text)

		plain, empty = sample(20, 0)
		left, a = sample(20, 2)
		right, b = sample(21, 2)
		if empty or plain != left or left != right:
			raise SystemExit('Expected the same legacy sync value and no digests by default')
		diff = first_difference(a, b)
		if not diff or not diff.startswith('frame 2: motion ') or ',' in diff:
			raise SystemExit(f'Expected only motion to differ at frame 2, got {diff}')
		_, inactive_a = sample(20, 2, True)
		_, inactive_b = sample(21, 2, True)
		inactive_diff = first_difference(inactive_a, inactive_b)
		if not inactive_diff or not inactive_diff.startswith('frame 2: lifecycle ') or ',' in inactive_diff:
			raise SystemExit(f'Expected only inactive state to differ at frame 2, got {inactive_diff}')
		print(f'Detected {inactive_diff}')
		print(f'Legacy sync value {plain} unchanged. Detected {diff}')


if __name__ == '__main__':
	main()
