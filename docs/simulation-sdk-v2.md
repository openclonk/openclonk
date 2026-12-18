# Python simulation guide

Choose the interface based on the content and the state you need to inspect.
Both run on a local native build with Python 3.8 or later and its standard
library. Neither starts a graphical client.

| Use case | Python entry point | Build target |
| --- | --- | --- |
| Step supported content, edit terrain and restore checkpoints | `from openclonk import Simulation` | `simulation-worker` |
| Run a standard scenario, issue C4Script commands and inspect logs | `from gameplay import gameplay` | `openclonk-server` |

For in-process embedding, see the [C++ guide](simulation-sdk.md).
The [architecture review](simulation-sdk-review.md) explains the loaders
and why the two modes have different capabilities.

## Getting started

In a configured native checkout, from the repository root, run

```sh
cmake --build build --parallel 2 --target simulation-worker openclonk-server
python tools/simulation/test_simulation.py build
python tools/simulation/test_gameplay.py build
```

For multi-configuration generators, pass the directory containing the
executables. Set PYTHONPATH to tools/simulation or place a script there.
For example, in PowerShell from the checkout root, run
`$env:PYTHONPATH = "$PWD/tools/simulation"` before launching Python.

## Standalone worker

This example uses the local OCTier definition. Check the
[content boundary](simulation-sdk.md#content-boundary) before choosing
a different scenario. Successful loading alone cannot establish that the
expected definitions or player callbacks are present.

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

## Standard gameplay from Python

Use `gameplay` for standard Clonks and their original scripts. It launches
one local `openclonk-server` with an isolated Tester profile, loads the
scenario's normal definitions and pauses at frame zero. This includes the
server's startup cost. The standalone `Simulation` worker remains the
smaller option for its supported definitions and checkpoints.

This example runs the existing movement tests and checks their actual
success summary. A successful process exit alone cannot establish that
the scenario assertions passed.

```python
from gameplay import gameplay

with gameplay("Tests.ocf/Movement.ocs", seed=1, frames=5000) as world:
    world.step(5000)
    if "All tests passed!" not in world.log or "ERROR:" in world.log:
        raise RuntimeError(world.log[-2000:])
```

- Sessions start paused. To inspect the initial crew in Minimal.ocs,
  call `world.step()` and then `actor = world.crew(world.user())`.
- `world.reload()` reloads the scenario at frame zero with the same seed.
  Discard previous handles. Reload preserves the remaining frame budget.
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

## Grouped gameplay requests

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

## Examples and measurements

The [Sword example](simulation-sword-example.md) shows how a scenario
can schedule a complete experiment internally. Its timing results apply to
that scenario. For a comparison of the worker and server startup paths, run
`python tools/simulation/benchmark.py --build build --frames 300 --trials 3`.

## Historical Windows measurements

The initial nine serial CTest entries passed. The worker suite covered five cases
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

### Idle material movement

The shared engine skips the two 10,000-slot passes when the material
mover count is zero. Positive counts can overestimate occupancy because
both passes count visits. The active loop and its execution order are
unchanged. The regression test exercises two idle-to-active transitions.

At the idle-mover change, all nine CTest groups passed. The full server ran 33 scenarios
twice and matched all 999 Phase 14 values. Replay, DebugRec and savegame
checks passed. Movement creates a standard Clonk on the server. The SDK
loader still skips the implicit Objects.ocd pack and uses OCTier for crew
tests. The server comparison does not establish standalone Clonk support.

For 5,000 SDK frames, median native stepping time over three runs fell
from 23.15 to 0.35 ms for LocalDefsOnly and from 101.96 to 75.08 ms for
OCTier with 20 actors and a movement command every 100 frames. Final
digests matched the original measurements. These local timings exclude
startup and are not performance guarantees for other scenarios.
