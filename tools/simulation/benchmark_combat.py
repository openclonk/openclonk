# Distributed under the ISC license. See COPYING.
"""Compare fresh and reloaded standard combat experiments, one server at a time."""
import argparse
import json
from pathlib import Path
from statistics import median
from time import perf_counter_ns

from combat import SCENARIO, SWING_FRAMES, run_swing
from gameplay import gameplay
from openclonk import ROOT


def measure_swing(world, distance, grouped):
    times = {'step': [], 'eval': []}
    request = world._request
    scripts = world.scripts
    evaluations = 0

    def send_group(*codes):
        nonlocal evaluations
        if not grouped:
            return tuple(world.script(code) for code in codes)
        evaluations += len(codes)
        start = perf_counter_ns()
        values = scripts(*codes)
        times['eval'].append(perf_counter_ns() - start)
        return values

    def timed(cmd, **args):
        nonlocal evaluations
        if cmd == 'eval':
            evaluations += 1
        start = perf_counter_ns()
        reply = request(cmd, **args)
        times[cmd].append(perf_counter_ns() - start)
        return reply

    # Instrument only the experiment. Keep probes out of the elapsed times.
    world.scripts = send_group
    world._request = timed
    try:
        start = perf_counter_ns()
        outcome = run_swing(world, distance)
        elapsed = perf_counter_ns() - start
    finally:
        del world._request, world.scripts
    outcome['rng_probe'] = world.script('Random(1000000)')
    if outcome['frame'] != SWING_FRAMES or outcome['attack'][0] <= outcome['start'][0]:
        raise RuntimeError(f'Unexpected movement: {outcome}')
    if not outcome['alive'] or outcome['damage'] != (9 if distance == 12 else 0):
        raise RuntimeError(f'Unexpected combat result: {outcome}')
    return dict(outcome=outcome, swing_ms=elapsed / 1e6,
                step_ms=sum(times['step']) / 1e6, step_calls=len(times['step']),
                eval_ms=sum(times['eval']) / 1e6, eval_calls=evaluations,
                eval_round_trips=len(times['eval']),
                python_ms=(elapsed - sum(times['step']) - sum(times['eval'])) / 1e6)


def measure_pair(build, distance, seed, grouped):
    start = perf_counter_ns()
    with gameplay(SCENARIO, seed, build=build, frames=2 * SWING_FRAMES) as world:
        startup = perf_counter_ns() - start
        fresh = measure_swing(world, distance, grouped)
        start = perf_counter_ns()
        world.reload()
        reload_time = perf_counter_ns() - start
        reused = measure_swing(world, distance, grouped)
        start = perf_counter_ns()
    shutdown = perf_counter_ns() - start
    return dict(fresh=fresh, reused=reused, startup_ms=startup / 1e6,
                reload_ms=reload_time / 1e6, shutdown_ms=shutdown / 1e6,
                fresh_ms=(startup + shutdown) / 1e6 + fresh['swing_ms'],
                reused_ms=reload_time / 1e6 + reused['swing_ms'])


def summarize(samples):
    medians = {k: median(s[k] for s in samples) for k in samples[0] if k.endswith('_ms')}
    for mode in ('fresh', 'reused'):
        medians[mode] = {k: median(s[mode][k] for s in samples)
                         for k in samples[0][mode] if k.endswith('_ms')}
    return dict(medians=medians, samples=samples)


def measure(build, distance, seed, trials):
    samples = {'sequential': [], 'grouped': []}
    expected = None
    for trial in range(trials):
        for mode in (list(samples) if trial % 2 == 0 else reversed(samples)):
            pair = measure_pair(build, distance, seed, mode == 'grouped')
            for phase in ('fresh', 'reused'):
                result = pair[phase]
                signature = (result['outcome'], result['eval_calls'], result['step_calls'])
                if expected is None:
                    expected = signature
                if signature != expected:
                    raise RuntimeError(f'{mode} {phase} trial {trial + 1}: {signature} != {expected}')
            samples[mode].append(pair)
    return dict(requested_distance=distance, seed=seed, trials=trials,
                sequential=summarize(samples['sequential']), grouped=summarize(samples['grouped']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--trials', type=int, choices=range(2, 8), default=3)
    parser.add_argument('--seed', type=int, default=42)
    args = parser.parse_args()
    print(json.dumps([measure(args.build, distance, args.seed, args.trials)
                      for distance in (12, 48)], indent=2))
