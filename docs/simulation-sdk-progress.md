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
