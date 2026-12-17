# Distributed under the ISC license. See COPYING.
"""Compare fresh and reloaded standard combat experiments, one server at a time."""
import argparse
import json
from pathlib import Path
from statistics import median
from time import perf_counter_ns

from combat import SCENARIO, SWING_FRAMES, run_swing
from gameplay import gameplay, oc_ctl
from openclonk import ROOT


def measure_swing(world, distance):
    times = {'step': [], 'eval': []}
    request = world._request

    def timed(cmd, **args):
        start = perf_counter_ns()
        reply = request(cmd, **args)
        times[cmd].append(perf_counter_ns() - start)
        return reply

    # Instrument only the experiment. Keep probes out of the elapsed times.
    world._request = timed
    try:
        start = perf_counter_ns()
        outcome = run_swing(world, distance)
        elapsed = perf_counter_ns() - start
    finally:
        del world._request
    outcome['rng_probe'] = world.script('Random(1000000)')
    if outcome['frame'] != SWING_FRAMES or outcome['attack'][0] <= outcome['start'][0]:
        raise RuntimeError(f'Unexpected movement: {outcome}')
    if not outcome['alive'] or outcome['damage'] != (9 if distance == 12 else 0):
        raise RuntimeError(f'Unexpected combat result: {outcome}')
    return dict(outcome=outcome, swing_ms=elapsed / 1e6,
                step_ms=sum(times['step']) / 1e6, step_calls=len(times['step']),
                eval_ms=sum(times['eval']) / 1e6, eval_calls=len(times['eval']),
                python_ms=(elapsed - sum(times['step']) - sum(times['eval'])) / 1e6)


def status_probe(world, count=10):
    """Compare sequential round trips with independent reads sent together."""
    start = perf_counter_ns()
    for _ in range(count):
        world._request('status')
    sequential = perf_counter_ns() - start
    start = perf_counter_ns()
    with oc_ctl._connect_socket(world._socket, world._timeout) as sock:
        sock.sendall(b'{"cmd":"status"}\n' * count)
        with sock.makefile('rb') as stream:
            for _ in range(count):
                reply = json.loads(stream.readline())
                if not reply.get('ok') or reply['frame'] != world.frame:
                    raise RuntimeError(f'Unexpected status: {reply}')
    return sequential / 1e6, (perf_counter_ns() - start) / 1e6


def measure(build, distance, seed, trials):
    samples = []
    for trial in range(trials):
        start = perf_counter_ns()
        with gameplay(SCENARIO, seed, build=build, frames=2 * SWING_FRAMES) as world:
            startup = perf_counter_ns() - start
            fresh = measure_swing(world, distance)
            start = perf_counter_ns()
            world.reload()
            reload_time = perf_counter_ns() - start
            reused = measure_swing(world, distance)
            expected = samples[0]['fresh']['outcome'] if samples else fresh['outcome']
            if fresh['outcome'] != expected or reused['outcome'] != expected:
                raise RuntimeError(f'Combat diverged in trial {trial + 1}: {fresh}, {reused}')
            sequential, grouped = status_probe(world)
            start = perf_counter_ns()
        shutdown = perf_counter_ns() - start
        samples.append(dict(fresh=fresh, reused=reused, startup_ms=startup / 1e6,
                            reload_ms=reload_time / 1e6, shutdown_ms=shutdown / 1e6,
                            ten_status_ms=sequential, ten_grouped_ms=grouped,
                            fresh_ms=(startup + shutdown) / 1e6 + fresh['swing_ms'],
                            reused_ms=reload_time / 1e6 + reused['swing_ms']))
    medians = {k: median(s[k] for s in samples) for k in samples[0] if k.endswith('_ms')}
    for mode in ('fresh', 'reused'):
        medians[mode] = {k: median(s[mode][k] for s in samples)
                         for k in samples[0][mode] if k.endswith('_ms')}
    return dict(requested_distance=distance, seed=seed, trials=trials, medians=medians, samples=samples)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--trials', type=int, choices=range(2, 8), default=3)
    parser.add_argument('--seed', type=int, default=42)
    args = parser.parse_args()
    print(json.dumps([measure(args.build, distance, args.seed, args.trials)
                      for distance in (12, 48)], indent=2))
