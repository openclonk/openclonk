# Distributed under the ISC license. See COPYING.
"""Measure serial end-to-end runs. No timing thresholds in CI."""
import argparse
import json
from pathlib import Path
from statistics import median
import sys
from time import perf_counter_ns

from openclonk import ROOT, Simulation

sys.path.insert(0, str(ROOT / 'tools'))
from ci_checksum import WINDOWS, provide_data
from ci_scenarios import run


def measure(build, name, frames, trials):
    server = build / ('openclonk-server.exe' if WINDOWS else 'openclonk-server')
    samples = []
    for trial in range(trials):
        sample = {}
        # Alternate order to distribute filesystem cache effects.
        for mode in (('sdk', 'server') if trial % 2 == 0 else ('server', 'sdk')):
            if mode == 'sdk':
                start = perf_counter_ns()
                with Simulation('Tests.ocf/' + name, build=build, frames=frames) as sim:
                    sim.join('Tester')
                    sample['sdk_load_ms'] = (perf_counter_ns() - start) / 1e6
                    sample['sdk_step_ms'] = sim.step(frames) / 1e6
                    before_digest = perf_counter_ns()
                    sample['digest'] = sim.digest()
                    overhead = perf_counter_ns() - before_digest
                sample['sdk_ms'] = (perf_counter_ns() - start - overhead) / 1e6
            else:
                ok, message, seconds, log, sync, _ = run(str(server), name, dict(frames=frames, timeout=30))
                if not ok or f'Quitting after {frames} frames' not in log:
                    raise RuntimeError(f'{name}: {message}\n{log[-1000:]}')
                sample['server_ms'] = seconds * 1000
                sample['server_sync'] = sync
        for key in ('digest', 'server_sync'):
            if samples and samples[0][key] != sample[key]:
                raise RuntimeError(f'{name}: {key} diverged at trial {trial + 1}')
        samples.append(sample)
    return dict(scenario=name, frames=frames, seed=1, samples=samples,
                medians={k: median(s[k] for s in samples) for k in sample if k.endswith('_ms')})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--trials', type=int, choices=range(2, 8), default=3)
    parser.add_argument('--frames', type=int, default=300)
    args = parser.parse_args()
    if not 1 <= args.frames <= 5000:
        parser.error('Choose 1 to 5000 frames')
    build = args.build.resolve()
    provide_data(str(build))
    results = [measure(build, name, args.frames, args.trials)
               for name in ('LocalDefsOnly.ocs', 'PXSAndSmoke.ocs')]
    print(json.dumps(results, indent=2))
