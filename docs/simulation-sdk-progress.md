# Simulation SDK v1

Starting point is Phase 14 at fec12d1ad. Work stays on the local
engine/simulation-sdk-v1 branch. Windows builds use at most two jobs and
tests run serially. Stop on an unexpected engine crash. Linux remains paused.

## Acceptance checklist

- [x] Link an independent C++ example using only a public SDK header.
- [x] Load authored content and run three existing gameplay scenarios.
- [x] Join players, control crew, interact with objects and edit terrain.
- [x] Resume a deterministic checkpoint and alternate two isolated worlds.
- [x] Compare the Windows regression suite against the Phase 14 baseline.
- [x] Document supported inputs, API, limitations and reproducible commands.

Rendering, concurrent stepping and networking are outside this milestone.

## Windows verification

The [SDK guide](simulation-sdk.md) covers the public API, separate consumer,
supported content and verification commands. The first packages exposed
the SDK at 7abc3e847 and added the independent consumer at 5ccf012b2.

The Windows client, server and SDK targets built with two jobs and LTO
disabled. The separate C++17 example used only the public include directory.
Archive inspection confirmed that the SDK excludes ClonkMain.

All eight serial CTest entries passed. The SDK tests exercised OCTier
crew commands and containment, scheduled lava on the PXSAndSmoke map,
two players and independent terrain edits in LocalDefsOnly, and the
issue1263 line object. OCTier matched a resumed copy for 90 consecutive
frames. The crew death test also passed without an application instance.

The server regression suite ran 33 scenarios twice with no skips or
failures. All 999 values matched Phase 14, including the 33 final sync
values and 161 checkpoints with six components each. The sorted,
LF-terminated SHA-256 was
`ce92877a1a31371599372ce3fc991f57eeee62557d6d401b8af6ca01d788892c`.
This broader suite uses the full server. It does not imply that the
standalone loader supports every scenario.

The original ProfileSlice recording and fresh DebugRec playback stayed in
sync. Replay, savegame continuation and object reference checks passed.
Headless and hidden inspection each linked 159 callbacks after reload
and shut down cleanly.

## Resolved Windows access violation

The original ScheduledLava run reported 0xc0000005. Under the debugger,
removing the SDK world's explicit teardown reproduced the fault at
C4ScriptHost::UnlinkOwnedFunctions in C4ScriptHost.cpp. The stack led
through the script host destructor during C4AulScriptEngine destruction,
after the test had finished stepping. Restoring explicit teardown made
the same isolated debugger run exit successfully.

The SDK now deletes objects and clears players, then clears the scenario
script before clearing the script engine, with the world active throughout.
Loading runs after construction so exceptions also follow this cleanup
path. Separately, crew death and membership checks use the owning world's
players. The old unsupported-call test now checks Music because the SDK
accepts silent Sound calls.
