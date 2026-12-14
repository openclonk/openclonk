# Engine library dependencies

The client and headless server link `libopenclonk`, which links `libc4script`,
which links `libmisc`. Each target inherits its lower layers through CMake.
The standalone script runner and map editor start at `libc4script`. The group
utility starts at `libmisc`.

## Simulation ticks

Within `libopenclonk`, `C4Application::AdvanceGame` decides whether a frame can
run. It services the network, checks control readiness and pause state, snapshots
render interpolation, then applies controls. Controls can end the session or
start a paused multi-mouse setup. Neither case advances the simulation clock.

`C4Game` owns one `C4Simulation`. Its existing world and counter references
alias that instance. `C4Simulation::Step` advances the clock once, then runs
objects in reverse order, object maintenance, effects, terrain particles, mass
movers, weather, landscape and players. Preserve this order and the independent
tick counters when changing savegame or replay code. A restored counter can
have a different phase from the frame number modulo its period.

The application supplies synchronous hooks for frame scheduling and render
particles, seasonal colour changes and DebugRec markers. Once the step returns,
the application handles messages, input, game-over checks and synchronization.
Keep new presentation and pacing decisions on the application side.

The clock and weather tests in `tests/C4SimulationTest.cpp` run without an
application. Weather still consumes the shared synchronized random stream.
Object execution, script callbacks and material reactions can still reach the
active game, so independent worlds in one process are not yet supported.

## Where integrations belong

- Select a logger in each executable. The client and server compile C4Log,
  the command-line utilities and web transport smoke test compile C4SimpleLog,
  and the map editor and unit tests supply their own implementations.
- Keep synchronized draw counting in C4Random. The application installs the
  random observer and the interpreter's tracing callbacks after command-line
  parsing. C4Record owns the DebugRec packet format. The random observer has
  the same process-wide scope as the synchronized generator.
- The interpreter owns its optional debugger and releases it on script engine
  clear. The engine provides the TCP implementation. A script host can supply
  a C4ScriptDefinitions registry for includes, appends and definition callbacks,
  or pass a null registry for standalone execution.
- The caller of RegisterParentFolders supplies the operation for opening the
  outer group. Only the game needs to know about application search paths.

## Verify the archive order

Configure with `-DENABLE_LTO=OFF`, build the server, then run

```sh
ctest --test-dir build -R library_dependencies --output-on-failure
```

The check uses Python and either MSVC link /dump or nm. It skips registration
when these tools are unavailable or LTO is enabled. It flags a symbol required
by a lower archive and supplied only by a higher one, even if a particular
executable never uses that archive member. It does not check header dependencies
or services supplied by executables. Standalone hosts still provide adapters
for effects, relative paths, definition inclusion and file removal.
