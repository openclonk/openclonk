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

`C4Game` owns one `C4Simulation`. Its read-only `Clock` reference exposes
the frame number and tick counters together. Access weather, terrain particles,
mass movers and map scripts through the simulation. `C4Simulation::Step`
advances the clock once, then runs objects in reverse order, object maintenance,
effects, terrain particles, mass movers, weather, landscape and players.
Preserve this order and the independent tick counters when changing savegame
or replay code. A restored counter can have a different phase from the frame
number modulo its period.

The application supplies synchronous hooks for frame scheduling and render
particles, seasonal colour changes and DebugRec markers. Once the step returns,
the application handles messages, input, game-over checks and synchronization.
Keep new presentation and pacing decisions on the application side.

Render particles advance once at frame start, before objects change the world.
Their value providers read live wind, terrain and attachment data. Running
the update on the game thread also keeps it out of section changes and shutdown.
The headless build skips visual particles entirely.

The opt-in state digest includes a separate lifecycle field for object layers,
command targets, effect timing and inactive objects. It supplements the original
five fields and leaves the multiplayer sync value unchanged.

The clock and weather tests in `tests/C4SimulationTest.cpp` run without an
application. Weather still consumes the shared synchronized random stream.
Object execution, script callbacks and material reactions can still reach the
active game, so independent worlds in one process are not yet supported.

## Object references across frames

Use `C4Object::GetHandle()` for transient, main-thread observers that can
accept a missing object. Resolve with `Get()` at the point of use and again
after a callback that can invalidate the object. A handle owns no game object.
The first observer creates a generation token. Copies observe the same token
through weak references. A new generation cannot revive an old handle, even
when the object is reactivated at the same address.

`C4Game::ClearPointers` invalidates that generation after removing attached
messages, so their script values are released synchronously. Deactivation
without pointer clearing preserves handles. Object teardown and deserialization
also invalidate the token. The drag image and the drag source may be different
objects. Losing the image alone leaves the drag in progress.

Commands and mesh animation providers use `C4ObjectRef`. During loading it
holds the saved object number until all objects are available, then binds a
handle. Repeating resolution preserves an existing handle. Saving before
resolution preserves the pending number. Each animation update resolves its source once. The command owner is
still a direct pointer because the object owns its stack. Clearing that object
detaches its own commands. Other stacks and animation nodes need no visit.

Direct references that still require a sweep use `C4ObjectPtr`. Assigning or
restoring one marks the target for its entire lifetime. Copies share the same
already marked target. Clearing the mark on reassignment would be unsafe
because another pointer could still refer to that object.

After `AssignRemoval` clears script references, including effect command
targets, an unmarked object with no containment links can skip the sweep of
active and inactive objects. Live objects, including those being deactivated,
keep the full cleanup path. When adding a new reference, use a handle or ensure
the target is marked before relying on the sweep. The marker is never saved.

Keep explicit cleanup when removal has side effects such as cancelling a drag.
Use the existing numbered references for savegames and the existing script
values for C4Script. Generation tokens are local to the process and must stay
out of serialization, synchronization and replay data.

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

## Definition loading

The game creates a short-lived C4DefLoader for scenario startup, editor file
drops and definition reloads. The loader uses the game directly for the definition
registry, scenario exclusions, progress and additional system groups. Each
load replaces the full definition. The script function `ReloadDef` still
accepts its legacy flags argument and ignores it. The scenario root already
has its system scripts loaded. Nested groups load theirs after their children.

C4DefLoadContext supplies the language, sound, mesh materials, shader files,
configuration, script engine, string table and optional file monitor and image
preloader for one synchronous operation. The map editor registers the map
library with its own script engine and loads only its script. It does not need
mesh resources or a substitute implementation of the game loader.

C4DefList owns definitions, localized folder names and skeletons. A missing
pack fails the current load, while a pack containing no definitions is valid.
C4DefLoader rebuilds lookup tables and resolves skeletons after startup or
a successful in-place reload. C4Game coordinates synchronization, live object
updates, script relinking and recovery if a reload fails. StdMeshMaterialUpdate
keeps the original materials alive until meshes and instances have been updated.
This prevents a new material from reusing an address still held by a live mesh.
Reload walks both object lists and every additional graphic. On failure,
removing a definition rebuilds the lookup table before freeing the definition,
even if the failed load changed its ID. Relinking rebuilds each script's
include and append list from the remaining scripts. Reload removes only the
affected objects' collision masks before replacing their bitmap. Inactive
objects regain their masks when reactivated.

Run `python3 tools/ci_script_inspection.py build` to check nested definitions,
scenario exclusions, callback replacement, scenario reload, mesh materials
and target window cleanup. Pass `build/client --mode hidden` to exercise
attached particles in the graphical client. The runner owns the child process
and verifies the exit status after the control socket acknowledges quit.

## Spatial queries

C4Simulation constructs its landscape before its object collection. The
sector index borrows that landscape for its lifetime and reads the dimensions
when initialized. A scenario reload can change the wrapping periods without
leaving cached values in the index.

Build spatial predicates and distance sorts with the landscape from the
object collection being searched. Nested conditions and sorts use that same
reference. Sector selection, shape tests, and distance comparisons therefore
agree on which edges wrap. The WorldWrap scenario exercises seam crossings,
nested filters and sorts, and duplicate visits for multi-sector shapes.

When a script predicate removes an earlier match, ObjectCount counts surviving
matches. Sorted FindObject retains candidates for script queries. If a winner
disappears, it ranks the survivors with the cached sort used by FindObjects.
Predicates run once. A sort callback may run again during recovery.

## Object removal

C4GameObjects owns the active and inactive lists. Explicit activation and
removal of an inactive object both restore membership in the main list.
Only explicit activation refreshes graphics and calls OnSynchronized.

AssignRemoval guards against reentry before running script callbacks. It
clears references immediately and leaves the object in the main list until
the simulation reaches a removal tick and the delay has elapsed. The
collection then unlinks and deletes it without running cleanup callbacks again.

During shutdown or a section change, live objects still need cleanup. The
game supplies a synchronous callback when constructing the simulation.
The collection invokes it before changing a live object's status. Section
changes can retain the inactive list.

C4Game::ClearPointers coordinates script, player, transfer zone and object
reference cleanup alongside sound, input and GUI cleanup.
Targeted messages must release script values before handles are invalidated.
Sound cleanup precedes player cleanup, input and GUI cleanup follows it, and
light removal runs after effects. C4ObjectPresentation lets shared object code
request light removal, initial audibility, particle cleanup and birthday
notifications from the game.

Run `python3 tools/ci_savegame.py build` to exercise activation, inactive
removal, and both deletion and ejection of contents before and after reload.

## Player ownership and session services

C4Simulation constructs its player list with the same object collection used
for spatial queries. C4Game supplies the session parameters and a C4PlayerHost
that outlive the simulation. Pass the roster explicitly to ownership changes,
savegame repair and nested owner or controller filters. An unchanged owner
can refresh the object's color while preserving its controller.

On departure, broadcast RemovePlayer before selecting a successor. Prefer
the first joined teammate. Otherwise the last eligible non-hostile player
in roster order wins. Visit active objects before inactive objects.
OnOwnerRemoved takes precedence over automatic transfer. Crew removal waits
until the player is unlinked so relaunch scripts see the updated roster.
Validate both object lists after deletion and before refreshing menus.

The menu and editor request local joins through C4PlayerInfoList. Scripted
removal goes through the control queue. C4GameSave packages player files.
C4Game checks scenario replay status before saving local profiles.

C4PlayerHost supplies removal notifications, the network state for filename
checks and the control replay state for retirement. ValidPlr and Hostile
still use the active game for legacy callers.

Run `python3 tools/ci_savegame.py build` for controller persistence and
ownership transfer on both sides of a reload. Run
`python3 tools/ci_network.py build` for client departure and joining a
running game.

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
