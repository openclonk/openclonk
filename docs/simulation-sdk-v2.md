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

## Standard gameplay from Python

Use `gameplay` for standard Clonks and their original scripts. It launches
one local `openclonk-server` with an isolated Tester profile, loads the
scenario's normal definitions and pauses at frame zero. This includes the
server's startup cost. The standalone `Simulation` worker remains the
smaller option for its supported definitions and checkpoints.

Run these from the checkout after building the server.

```sh
python tools/simulation/combat.py --seed 42 --distance 12
python tools/simulation/combat.py --seed 42 --distance 48
python tools/simulation/test_gameplay.py build
```

The example clears a strip of terrain in Minimal.ocs and draws an Earth
floor. The attacker walks from x=100 toward a stationary enemy at x=180.
At frame 84 Python aims the Sword at the enemy and requests one swing.
The JSON result includes the actual separation at attack time and the
target's energy before and 20 frames after the swing. With seed 42 the
12-pixel swing took energy from 50 to 41. The 48-pixel swing missed.
The example calls the item's native script directly. It does not emulate
mouse input, run a defending AI or assign damage.

For a custom experiment, put tools/simulation on PYTHONPATH.

```python
from gameplay import gameplay
from combat import prepare_floor

with gameplay("Tests.ocf/Minimal.ocs", seed=42, frames=81) as world:
    world.step()  # Allow the initial profile to join.
    actor = world.crew(world.user())
    prepare_floor(world)
    world.script(f"Object({actor})->SetPosition(100, 105)")
    world.step(20)
    accepted = world.move_to(actor, 168, 110)
    assert accepted
    world.step(60)
    print(world.position(actor), world.is_alive(actor))
```

- `join("Enemy")` queues a script player and advances three frames.
  Scenarios can customize crew creation. Use `crew(player, index)` to
  obtain a session-local object number.
- `give(actor, "Sword")` creates an item in inventory and returns its
  object number. Check possession with `has_item(actor, "Sword")`.
  `use(actor, item, dx, dy)` takes relative aim. For continuous tools
  such as the Shovel, pass `phase="start"`, then step, update aim with
  `phase="hold"` as needed, and finish with `phase="stop"`.
- `script(code)` runs trusted global C4Script via the local control
  socket. Use only on a trusted host with trusted scripts. Complex
  results are display strings. Check `world.log` inside the context
  for script diagnostics and scenario test summaries.
- Both Python modes share a single slot per interpreter. Each session
  allows up to 100,000 frames. A gameplay step must advance exactly the
  requested positive frame count. An early game end raises an error.
  The server session has no SDK save/restore or standalone digest API.

## V2.5 combat timings

Run `python tools/simulation/benchmark_combat.py --trials 5 --seed 42`.
The JSON includes each observation and medians. Each pair starts a server,
runs one swing, calls `world.reload()` and repeats the swing in the same
process. Reload requires a paused frame-zero response and preserves the
remaining frame budget. Discard old player and object numbers after reload.
The benchmark compares movement, energy, survival and the next random
draw across all runs for each distance. This checks observable results,
not a complete state digest. Requested and actual distances can differ
because the native movement command may stop a pixel short.

Windows medians in milliseconds over five pairs per distance, one server
at a time, with 104 frames per swing.

| Measurement | 12 px | 48 px |
| --- | ---: | ---: |
| Fresh session total | 1535 | 1540 |
| Startup through paused frame zero | 661 | 670 |
| 23 script requests | 626 | 626 |
| 5 step requests | 143 | 143 |
| Other Python work including log reads | 7 | 7 |
| Shutdown and cleanup | 95 | 95 |
| Reload plus another swing | 1335 | 1353 |
| Scenario reload alone | 577 | 582 |

Fresh totals combine startup, first swing and the pair's final shutdown.
Reload totals describe an additional experiment in a running process.
Probes are excluded. Independently computed medians need not sum exactly.
Step and script times include transport, waiting and execution. They
cannot isolate native simulation CPU time.

A separate probe took 263 ms for ten sequential status requests and
26 ms for ten status requests sent together on one connection. The
[paused unthrottled scheduler](../src/game/C4Application.cpp#L1711)
uses a 26 ms interval. Grouping independent requests is worth measuring
in real combat before changing simulation logic or adding more workers.
Dependent commands must still wait for step completion. The status
probe alone does not measure a speedup for a complete swing.

## V2.6 grouped gameplay requests

Use `world.scripts(*codes)` for trusted evaluations that can run in order
at the same paused frame. The tuple contains one result per input.

```python
x, y, energy = world.scripts(
    f"Object({actor})->GetX()",
    f"Object({actor})->GetY()",
    f"Object({actor})->GetEnergy()")
```

All commands go out before Python reads any reply. A failed evaluation
raises an error with its one-based index. Later commands can still execute
and earlier changes remain in effect. Keep commands separate when the next
action depends on success or on a previous result. Each step still waits
for the server to pause. The input limit is 1 MiB of encoded JSON per group.

The V2.5 benchmark command now alternates sequential and grouped delivery
of the same 23 evaluations. It reports both modes instead of the standalone
status probe. Five Windows trials per distance and mode each ran a fresh
swing and a second swing after reload. The results and next random draw
matched across modes and trials for each distance.

| Median elapsed time (ms) | Sequential | Grouped |
| --- | ---: | ---: |
| 12 px, fresh session including startup and shutdown | 1497 | 1196 |
| 12 px, reload and swing | 1380 | 1060 |
| 48 px, fresh session including startup and shutdown | 1458 | 1209 |
| 48 px, reload and swing | 1352 | 1074 |

Script round trips fell from 23 to 12 with five unchanged step requests.
The 12 px swing itself fell from 758 to 493 ms in fresh sessions. Startup
and scenario reload still cost roughly 600 ms each. These local medians
are observations, not timing requirements for the tests.

## V2.7 continuous Sword experiments

Run a sequence in one loaded Minimal.ocs arena, or compare it against
reloading before each subsequent swing.

```sh
python tools/simulation/combat.py --series 12 48 12 48 --seed 42
python tools/simulation/benchmark_series.py --pairs 5 --trials 3 --seed 42
```

From Python, call `combat.swing_series([12, 48, 12, 48], seed=42)`.
The result contains ordered rounds with cumulative frames, requested
distance, measured horizontal distance and energy changes. Each round
costs 104 frames, allowing 1 to 961 rounds per session. The final
`rng_probe` samples the next random draw only after all rounds finish.

The players stay in the world. Each subsequent round replaces both
crew members, explicitly removes the old Sword before it can drop,
redraws the floor and equips a new Sword. After each swing the series
checks for two Clonks and one Sword and verifies the target started the
swing at 50 energy. The world clock and random stream continue advancing.

Replay the entire ordered schedule with the same seed to reproduce it.
Use separate sessions to vary seeds and reloads to repeat the same seed
or to isolate a case near the edge of weapon range. A continuous round
can reach a different position even with identical movement orders.

On Windows, ten alternating 12 and 48 pixel requests took a median
4.12 seconds continuously versus 10.78 seconds with reloads over three
trials per mode, including startup and shutdown. Recorded rounds and
the final random probe repeated within each mode. The continuous run
stopped one pixel farther away in five rounds and produced a different
final random draw. Both modes gave nine damage on every close swing
and zero on every distant swing. The comparison covers this experiment
only and does not establish full simulation state equivalence.

## V2.8 engine-driven Sword batches

Use `--batch` to submit the full distance schedule, advance all frames in
one step and read the results together. The original `--series` option
keeps Python in control of each phase for interactive experiments.

```sh
python tools/simulation/combat.py --batch 12 48 12 48 --seed 42
python tools/simulation/benchmark_series.py --pairs 5 --trials 3
```

With tools/simulation on PYTHONPATH, run a thousand swings in two serial
batches with distinct starting seeds.

```python
from combat import engine_series

batches = [engine_series([12, 48] * 250, seed=seed) for seed in (42, 43)]
hits = sum(row["damage"] > 0 for batch in batches for row in batch["rounds"])
```

The [SwordBatch scenario](../tools/simulation/SwordBatch.ocs/Script.c)
uses the same generated landscape settings as Minimal.ocs. A global effect
places standard Clonks at frame 4, requests movement at 24, aims and uses
the Sword at 84, and records the outcome at 104. It replaces the crew and
repeats for the next distance. The server still runs normal simulation
frames. The script handles this specific experiment and does not provide
a general checkpoint or independently reseed each round. The 961-round
session limit and continuous random stream from V2.7 still apply.

The benchmark now checks every recorded field and the final random probe
against Python control. On Windows, ten alternating 12 and 48 pixel
requests took a median 0.87 seconds with the engine schedule, 4.14 seconds
with Python control and 10.72 seconds with reloads over three trials per
mode. A 50-round comparison also matched exactly. A separate 961-round
batch completed all 99,944 frames. The two 500-round batches above took
8.10 seconds total in one local run including server startup and shutdown.
All 500 close swings dealt nine damage and all 500 distant swings missed.
These measurements describe this arena and workload only.

## Remaining v2 scope

Loading the full standard library inside the standalone worker remains
open. Server-backed gameplay tests do not establish standalone parity.
Linux verification remains paused.
