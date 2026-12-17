# Simulation SDK v1

Starting point is Phase 14 at fec12d1ad. Work stays on the local
engine/simulation-sdk-v1 branch. Windows builds use at most two jobs and
tests run serially. Stop on an unexpected engine crash. Linux remains paused.

## Acceptance checklist

- [x] Link an independent C++ example using only a public SDK header.
- [ ] Load authored content and run three existing gameplay scenarios.
- [ ] Join players, control crew, interact with objects and edit terrain.
- [x] Resume a deterministic checkpoint and alternate two isolated worlds.
- [ ] Compare the Windows regression suite against the Phase 14 baseline.
- [ ] Document supported inputs, API, limitations and reproducible commands.

Rendering, concurrent stepping and networking are outside this milestone.

## First Windows package

The static target links a standalone example without ClonkMain. LocalDefsOnly
loaded, a script player joined, an owned object was created and an Earth pixel
was written and read back. Two worlds matched through frame 30 after resuming
at frame 10. Both simulation CTest entries passed. This is a smoke test.
Gameplay coverage, crew commands and authored maps still need verification.

## Stopped during gameplay verification

The uncommitted package adds bitmap map loading, shared script helpers,
material insertion and SDK tests. The example and simulation_step passed
after the map changes. The first simulation_sdk_test run reported a Windows
access violation (0xc0000005) in SimulationSDK.ScheduledLava while testing
PXSAndSmoke. GoogleTest caught it without a stack and completed the same
invocation. LineObject passed and Crew failed to link OCTier due to missing
presentation and material functions. Results after the exception need an
isolated recheck. The local log is build/sdk-test.log.

No more engine runs after observing the exception. Next diagnostic is a
single ScheduledLava test under a debugger with first-chance access violation
breaks and GoogleTest exception handling disabled. Do not infer the cause
from the test name. The Phase 14 regression comparison remains pending.

## Source work after the stop

Added bindings for crew, animation and material queries, new-join callbacks,
container access and checks for independent worlds. Added the SDK guide.
The Windows SDK test, standalone example and step test compiled and linked
with two build jobs. No test executable was launched after the fault.
The crash is still undiagnosed and the new runtime behavior is unverified.

## Separate consumer build

Configured examples as its own top-level CMake project under Windows with
Ninja, RelWithDebInfo, HEADLESS_ONLY enabled and LTO disabled. The two-job
build completed all 258 steps. The example compiled as C++17 with only the
public include directory and linked through OpenClonk::Simulation. MSVC
archive inspection found the SDK wrapper and C4Simulation, with no ClonkMain.
The normal top-level build also configured and built its three simulation
targets. This package verifies compilation and linking only. Engine runs
remain stopped pending clearance to debug the known lava failure.
