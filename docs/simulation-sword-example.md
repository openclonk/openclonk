# Sword experiment and timing history

This optional example exercises the [Python gameplay interface](simulation-sdk-v2.md).
It depends on the full server and the unpacked content tree. The scheduler,
104-frame round and reset rules belong to the example. Other scenarios
can supply their own scripts and run without importing any combat code.

Run these from the checkout after building the server.

```sh
python tools/simulation/combat.py --seed 42 --distance 12
python tools/simulation/combat.py --seed 42 --distance 48
python tools/simulation/test_combat.py build
```

The example clears a strip of terrain in Minimal.ocs and draws an Earth
floor. The attacker walks from x=100 toward a stationary enemy at x=180.
At frame 84 Python aims the Sword at the enemy and requests one swing.
The JSON result includes the actual separation at attack time and the
target's energy before and 20 frames after the swing. With seed 42 the
12-pixel swing took energy from 50 to 41. The 48-pixel swing missed.
The example calls the item's native script directly. It does not emulate
mouse input, run a defending AI or assign damage.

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

## Grouped combat timings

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
