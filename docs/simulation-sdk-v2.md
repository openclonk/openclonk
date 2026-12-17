# Simulation SDK v2 progress

The first package builds on v1 at 806dd36eb. It adds a Python interface
to the [C++ SDK](simulation-sdk.md) through a persistent headless worker.
It requires Python 3.8 or later and uses only the standard library.

## Run a test

In a configured native checkout, from the repository root, run

```sh
cmake --build build --parallel 2 --target simulation-worker openclonk-server
python tools/simulation/test_simulation.py build
python tools/simulation/benchmark.py --build build --frames 300 --trials 3
```

For multi-configuration generators, pass the directory containing the
executables. Set PYTHONPATH to tools/simulation or place a script there.

```python
from openclonk import Simulation

with Simulation("Experimental.ocf/OCTier.ocs", seed=42, frames=180) as world:
    player = world.join("Blue")
    actor = world.crew(player)
    x, y = world.position(actor)
    accepted = world.move_to(actor, 120, 100)
    assert accepted
    world.save()
    world.step(90)
    assert world.position(actor)[0] > x
    expected = world.digest()
    world.restore()
    world.step(90)
    assert world.digest() == expected
```

Scenario paths resolve relative to planet unless absolute. The optional
build and planet arguments override both roots. Player and object handles
are integers. Use them only within their world and timeline. A save replaces
the one in-memory checkpoint. Restore keeps the remaining frame budget.
The step result is native elapsed time in nanoseconds.

Use trusted scripts and a single calling thread. Only one worker may be
open per Python interpreter. Separate Python processes do not share that
limit. The default total budget is 100,000 frames. Choose a lower value
with frames. The default response timeout is 30 seconds per command.
Timeouts terminate the child. No hard RAM or CPU cap is implemented.
Always use the context manager to release the worker.

## Initial Windows results

All nine serial CTest entries passed. The Python suite checks five cases
covering crew and containment, checkpoint replay, terrain and particle
updates, a standard GoldBar loaded as an explicit module, worker limits,
failed loads and timeout recovery.

The benchmark alternates execution order and starts fresh processes for
each trial. Both paths use seed 1 and one player. The SDK joins a script
player and the server loads an isolated player profile. The SDK total
excludes the diagnostic digest request. The server timer covers its normal
startup, run and shutdown. Each path checks its own repeated results.
These are different startup and content paths, so the timings measure the
cost of a test run and cannot establish equivalent simulation throughput.

Median milliseconds over three runs of 300 frames on Windows RelWithDebInfo

| Scenario | SDK load and join | SDK stepping | SDK total | Server total |
| --- | ---: | ---: | ---: | ---: |
| LocalDefsOnly | 30.8 | 1.5 | 34.7 | 214.8 |
| PXSAndSmoke | 35.8 | 357.4 | 401.2 | 1004.3 |

## Idle material movement

The shared engine skips the two 10,000-slot passes when the material
mover count is zero. Positive counts can overestimate occupancy because
both passes count visits. The active loop and its execution order are
unchanged. The regression test exercises two idle-to-active transitions.

On Windows, all nine CTest groups passed. The full server ran 33 scenarios
twice and matched all 999 Phase 14 values. Replay, DebugRec and savegame
checks passed. Movement creates a standard Clonk on the server. The SDK
loader still skips the implicit Objects.ocd pack and uses OCTier for crew
tests. The server comparison does not establish standalone Clonk support.

For 5,000 SDK frames, median native stepping time over three runs fell
from 23.15 to 0.35 ms for LocalDefsOnly and from 101.96 to 75.08 ms for
OCTier with 20 actors and a movement command every 100 frames. Final
digests matched the original measurements. These local timings exclude
startup and are not performance guarantees for other scenarios.

## Remaining v2 scope

The standard GoldBar test uses the existing explicit module loader.
The full Objects.ocd dependency tree, standard Clonk, tools, buildings
and complete missions remain unverified. Next, exercise a standard
resource and tool together in a scripted scenario, preserve their state
across a checkpoint, and expand the loader based on actual missing
dependencies. Keep the one-engine limit and two-job build limit. Linux
verification remains paused.
