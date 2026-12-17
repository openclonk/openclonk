# Simulation SDK v2.9 architecture review

## Decision

Close the experimental SDK milestone and prepare it for review. The
supported subset can be embedded and tested from a checkout. Standard
gameplay is available through the existing headless server. A caller
chooses that path explicitly. Keep this distinction in release notes.

The original [v1 acceptance checklist](simulation-sdk-progress.md) covers
embedding, world isolation, checkpoints, gameplay inputs, regression
comparisons and documentation. The v2 work added Python access and tested
the limits of both execution paths. A dedicated balance framework, a
separate simulation implementation and parallel stepping are outside
this scope.

## What is independent today

| Layer | What the caller gets | Remaining dependency |
| --- | --- | --- |
| [C++ API](../include/openclonk/Simulation.h) | A caller-owned world, step, queries, commands and opaque checkpoints | Native engine build and unpacked compatible content |
| [Python worker](../tools/simulation/openclonk.py) | The same subset in a private child with one checkpoint slot | [Worker binary](../tools/simulation/worker.cpp) and its line protocol |
| [Python gameplay](../tools/simulation/gameplay.py) | Standard scenario startup, frame control, scripts, logs and reload | Server executable, temporary profile and [local control socket](../tools/oc_ctl.py) |
| [Scenario example](simulation-sword-example.md) | A reproducible schedule for one workload | Its own C4Script, definitions and reset assumptions |

The [game tick](../src/game/C4GameTick.cpp) and the [embedded world](../src/simulation/Simulation.cpp)
both call [C4Simulation::Step](../src/game/C4Simulation.cpp). The game
supplies integration hooks. The embedded host uses empty step hooks and
implements player and presentation callbacks without a window or network
session. Preserve this shared simulation path.

## Where the boundary still matters

1. **Build dependencies.** The [CMake target](../CMakeLists.txt) consumes
   `openclonk-server-objects` with the server entry point excluded. Even
   the external consumer compiles application, console and network sources.
   The public header keeps those types private. Splitting the build graph
   would require removing real link dependencies. Revisit this if a consumer
   needs a smaller dependency set or an installable library.
2. **World lifetime.** Each world owns its simulation and script engine.
   [SimulationScope](../src/game/C4SimulationScope.h) activates the world
   for legacy callbacks. Interned strings are shared, and the host must
   destroy objects and scripts in order while the world is active. Tests
   cover alternating worlds on one thread. Keep that contract until shared
   state and concurrency have been audited and tested.
3. **Content.** The [standalone loader](../src/game/C4Simulation.cpp)
   skips the default Objects.ocd pack and binds selected script helpers.
   A definition named Clonk in LocalDefsOnly is local. For the standard
   Clonk, use the server. Extending the loader should begin with a concrete
   unsupported scenario and a test for its required callbacks.
4. **Reproducibility.** Checkpoints rely on unchanged content and may be
   unavailable during pending removal. Digests omit some script and particle
   state. Compare gameplay outcomes too. Server reload starts a new timeline.
   Continuous batches retain the world clock and random stream. The earlier
   999-value comparison covers the full server regression corpus only.
5. **Maintenance.** The two Python interfaces have different semantics for
   joining, stepping and restoring state. Keep them explicit. Their shared
   limits and single-session lock apply within one interpreter. Private
   control helpers and the worker protocol can change together with the
   checkout. Avoid promising a stable external protocol or binary ABI.

## Completion checks

From a configured main checkout with GoogleTest, GoogleMock and Python
available, build the test dependencies and run the SDK checks serially.

```sh
cmake --build build --parallel 2 --target simulation-tests
ctest --test-dir build -j1 --stop-on-failure --output-on-failure -R "^simulation_"
```

- The [external example](../examples/CMakeLists.txt) builds separately
  against the public target and runs against the checkout's planet directory.
  See the [embedding instructions](simulation-sdk.md).
- `simulation_sdk`, `simulation_step` and `simulation_example` exercise
  the native boundary. `simulation_python` covers the worker and recovery.
- `simulation_gameplay` exercises the server independently of the example,
  including reload, inventory, frame limits and Movement.ocs.
  `simulation_combat_example` retains the application-specific comparisons.
  Timing is diagnostic and has no pass threshold.

## Upstream handoff

On Windows, the v2.9 build target completed with two jobs, all 11 CTest
groups passed serially, and the separately configured C++ consumer matched
checkpoint digests through frame 30. Both Python guide examples ran
successfully. This consolidation changed test organization and documentation
only. It did not rerun the 999-value server comparison.

Linux and Qt verification
of this branch is still pending. Before merging, review the final diff
against the intended upstream base, run the native consumer and serial
tests on the supported build configurations, and refresh the full server
regression, replay and savegame evidence against the proposed merge commit.
Keep the [historical verification record](simulation-sdk-progress.md)
separate from that final result. No further example features are needed
for the experimental SDK review.
