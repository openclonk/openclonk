# Distributed under the ISC license. See COPYING.
"""Time equivalent distance schedules with and without scenario reloads."""
import argparse
import json
from pathlib import Path
from statistics import median
from time import perf_counter

from combat import SCENARIO, SWING_FRAMES, engine_series, run_swing, swing_series
from gameplay import gameplay
from openclonk import ROOT


def reload_series(distances, seed, build):
    rounds = []
    with gameplay(SCENARIO, seed, build=build, frames=len(distances) * SWING_FRAMES) as world:
        for index, distance in enumerate(distances):
            if index:
                world.reload()
            rounds.append(dict(requested_distance=distance, **run_swing(world, distance)))
        return dict(rounds=rounds, rng_probe=world.script('Random(1000000)'))


def measure(build, seed, pairs, trials):
    distances = [12, 48] * pairs
    methods = {'reload': reload_series, 'continuous': swing_series, 'engine': engine_series}
    times = {name: [] for name in methods}
    results = {}
    for trial in range(trials):
        for name in (methods if trial % 2 == 0 else reversed(methods)):
            start = perf_counter()
            result = methods[name](distances, seed, build)
            times[name].append(perf_counter() - start)
            if result != results.setdefault(name, result):
                raise RuntimeError(f'{name} diverged on trial {trial + 1}')
    if results['engine'] != results['continuous']:
        raise RuntimeError('Engine schedule diverged from Python schedule')
    for index, (baseline, current) in enumerate(zip(results['reload']['rounds'],
                                                    results['continuous']['rounds']), 1):
        for key in ('start', 'target', 'before', 'after', 'alive'):
            if baseline[key] != current[key]:
                raise RuntimeError(f'Round {index} differs in {key}: {baseline}, {current}')
        if current['damage'] != (9 if index % 2 else 0) or current['frame'] != index * SWING_FRAMES:
            raise RuntimeError(f'Unexpected round {index}: {current}')
    return dict(seconds=times, median_seconds={k: median(v) for k, v in times.items()},
                results=results)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--seed', type=int, default=42)
    parser.add_argument('--pairs', type=int, choices=range(1, 21), default=5)
    parser.add_argument('--trials', type=int, choices=range(2, 8), default=2)
    args = parser.parse_args()
    print(json.dumps(measure(args.build, args.seed, args.pairs, args.trials), indent=2))
