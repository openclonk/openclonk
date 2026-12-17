# Engine library dependencies

For the public C++ target and example, see [Embedding a simulation](simulation-sdk.md).

The client and headless server link `libopenclonk`, which links `libc4script`,
which links `libmisc`. Each target inherits its lower layers through CMake.
The standalone script runner and map editor start at `libc4script`. The group
utility starts at `libmisc`.

## Header dependencies and incremental builds

Keep serialization adapters in the implementation file when only
`CompileFunc` needs them. Code that uses key constants can include
`platform/C4KeyCodes.h` without the window class. Graphics resources use
`gui/C4GuiFacets.h` for the scroll bar and caption pieces. The sound system
holds a list of modifier pointers, so only code that operates on the
modifiers needs their script-backed definitions.

To check the effect of a header change with Ninja, build `openclonk-server`
and inspect `ninja -C build -t deps`. Restrict the count to object files
reachable from `ninja -C build -t graph openclonk-server`. For changes to
several files, count each affected object once, including directly edited
sources. When moving declarations, account for edits to their new headers.

On Windows, the same 234 engine source files recorded 12,517 project header
dependencies at `87d9c69db` and 11,769 after the split. Of the last 500
non-merge commits affecting `src` through `03b2aaa1f`, 298 touched a header
in the baseline dependency graph. Applying those file changes to both graphs
estimated 27,978 and 25,065 object compilations respectively. This estimate
weights every object equally and excludes linking. Measure elapsed build
time separately with the same compiler, configuration and job limit.

## Simulation dependency audit

The Phase 7 baseline (commit `cf05e080d`) has the following direct lookups.
Count each match in the immediate directory's C++ implementation files with
`rg -o --no-filename '\bC4\w+::(Active|Instance)\(\)' -g '*.cpp' --max-depth 1 src/object | sort | uniq -c`
and repeat for the other directories. These are textual counts. They include
rendering and setup code, omit calls through helpers and headers, and do not
measure how often a lookup runs.

| Directory | Game | Application | Landscape | Other active services | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| src/object | 116 | 88 | 56 | 39 | 299 |
| src/landscape | 275 | 70 | 56 | 112 | 513 |
| src/player | 134 | 28 | 4 | 7 | 173 |
| src/game | 568 | 523 | 24 | 215 | 1330 |
| src/script | 8 | 5 | 0 | 144 | 157 |

The Phase 8 checkpoint uses the same search. Direct lookups across these
five directories fell from 2,472 to 1,921. The standalone tests below
measure which operations can run without an application.

| Directory | Game | Application | Landscape | Other active services | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| src/object | 64 | 85 | 5 | 28 | 182 |
| src/landscape | 157 | 70 | 14 | 67 | 308 |
| src/player | 24 | 24 | 0 | 7 | 55 |
| src/game | 521 | 524 | 15 | 177 | 1237 |
| src/script | 8 | 5 | 0 | 126 | 139 |

### Phase 9 simulation checkpoints

`C4Simulation::SaveCheckpoint()` captures an in-memory checkpoint between
ticks. Keep the returned shared pointer for as many restores as needed.
The source simulation can be destroyed before the next restore. The
checkpoint has no disk encoding. Existing game saves continue to use
the game archive format.

Prepare a fresh simulation with the same scenario settings, definitions,
materials, textures, linked scripts and joined player identities. Leave
its landscape and object list empty and do not start effects. Call
`RestoreCheckpoint(*checkpoint)` before advancing the first tick. Use a
separate script engine per simulation. A shared string table must outlive
the simulations. Execution is sequential on one thread.

- Save returns an empty pointer for an uninitialized world or while deleted
  objects await their removal sweep. Wait for the sweep before saving.
- Restore checks the destination, object and graphics IDs, occupied texture
  slots and player identities before allocating terrain. The caller must
  supply matching content. IDs alone cannot detect changed scripts or
  material properties. Discard a destination if loading fails or a compiler
  exception interrupts the restore.
- The checkpoint owns both terrain layers, the scan position, wrapping,
  gravity, borders, weather, particles, mass movers, tick phases and random
  generator state. Solid masks are lifted for capture and rebuilt by the
  object load path. The destination keeps its own host and trace recorder.
- Player and inactive object records register their references before the
  script engine writes the shared value table. Restore creates all objects
  before resolving references. Graphics, overlays and attached meshes use
  the destination definition list. Scenario properties resolve saved object
  numbers even though the scenario itself is a static script root.

`SimulationStep.CheckpointContinuesWithoutApplication` saves during a fall
with a pending command, an inactive target, a script player and two timers.
It checks a missing graphics definition before loading, then compares the
restored and original worlds for 40 ticks using the same state digest as
the scenario runner. It checks timer order, scores and random draw counts
separately. Each world takes a turn surviving the other. The test restores
the same checkpoint again after both worlds have been destroyed.

### Phase 10 standalone scenario startup

Create a fresh simulation with its own script engine, scenario settings
and host. Keep a string table active for the lifetime of those objects.
With the standalone test host and the repository root as the working
directory, load and advance a simulation as follows.

```cpp
if (!sim.LoadScenario("planet/Tests.ocf/Minimal.ocs", "planet/Material.ocg", 42))
    return false;
sim.Step(sim.Scenario.Weather, {});
auto checkpoint = sim.SaveCheckpoint();
```

The loader reads `Scenario.txt`, the texture list and material definitions,
registers local DefCore IDs and links their `Script.c` files. The engine's
procedural map generator uses the number of joined players, with a minimum
of one. No player joins automatically. The simulation expands the map, sets its borders,
gravity and scan settings, initializes object sectors and starts weather.
Texture names are available without decoding image or shape data. Terrain
using custom texture shapes can differ from the full game.

To resume, pass `checkpoint.get()` as the fourth argument on a fresh world
with the same content. This loads the definitions and materials again and
uses the checkpoint's terrain and random stream. The saved pixel layers
support simulation ticks. The original editable map is absent after restore.
The caller must check for an empty checkpoint first. Discard a world if
loading fails.

### Phase 11 scripted startup and shared definitions

Use `[Definitions]` in `Scenario.txt` to select shared definition groups
relative to the directory containing the supplied material group. For
example, with `planet/Material.ocg`, this loads the shared icon definitions.

```ini
[Definitions]
Definition1=Objects.ocd/Icons.ocd
```

Each path component must name an `.ocd` group. Both slash styles work.
`LocalOnly=1` skips shared groups. The loader visits selected groups and
their children before local definitions. Duplicate IDs fail the load.
Each world owns its definitions and scripts even when the files are shared.

The linker resolves includes and appends and runs `Definition` callbacks
before generating terrain. On fresh startup the scenario's `Script.c`
receives `Initialize()` after the landscape, object sectors and weather
are ready. On checkpoint restore the loader relinks definitions, then
restores the saved script state and effects without repeating `Initialize()`.
Link and startup errors reach the caller's script error handler and fail
the load even if the handler does not maintain the engine error count.

Scripts can use core functions, game constants, random draws, effects,
landscape dimensions and wrapping, gravity, wind and material names,
indices and counts. Use the application for the full default `Objects.ocd`
pack, the full `System.ocg` library, authored maps, `Objects.c`, local
material groups, environment placement, crew setup and savegames.
The implicit `Objects.ocd` entry remains skipped.

`SimulationStep.ScriptedScenarioWithSharedDefinitions` creates a temporary
scenario whose nested definition references a shared icon. Startup reads
terrain dimensions and material counts, sets gravity and starts a timer.
The test compares script values and state digests over 20 ticks after
restore. It also checks missing modules, local-only loading, unavailable
functions, startup exceptions and restoration of both diagnostic handlers.

`SimulationStep.LoadScenarioWithoutApplication` exercises three unmodified
scenarios from Tests.ocf. Minimal checks seed repeatability, terrain changes
with a different seed and 20 ticks of checkpoint continuation. LocalDefsOnly
loads a Clonk definition. IncludeTest checks that DummyChild inherits its
parent's action map. Missing scenarios and Random's scripted map fail to
load. Run these checks with the [standalone tick test](#standalone-tick-test).

### Phase 12 object creation and ownership

Both the game and standalone scripts use `C4Simulation::NewObject`.
`CreateObject` centers the completed object at the requested position.
`CreateObjectAbove` keeps its bottom at that position. Coordinates are
relative to the calling object. The object enters its world's lists
before `Construction(creator)`, so construction can create more objects.
Reaching full completion calls `Initialize()`. Removal in either callback
makes the creation call return nil. Standalone creation also returns nil
during definition linking, before the landscape is ready.

An omitted owner defaults to the creator's controller, or `NO_OWNER` for
a scenario call. Standalone scripts can use `GetX`, `GetY`, `GetCon`,
`GetOwner`, `GetController`, `SetOwner` and `RemoveObject`. Unknown player
numbers fail creation and ownership changes. To use player-owned objects,
join crewless script players with `PIF_NoScenarioInit` before `LoadScenario`.
Supply the same identities before restoring. Player joining and crew
placement through scenario scripts still require the application.

`SimulationStep.ScenarioCreatesOwnedObjects` creates a parent and child
from script, checks their positions and references after restore, transfers
the child to `NO_OWNER` in both worlds and compares 20 ticks. It also checks
that removing an object in `Construction` blocks checkpoint capture until
the removal sweep. See `World::JoinBot` in the same test for player setup.

### Phase 13 object searches and inventories

`FindObject`, `FindObjects` and `ObjectCount` use the calling simulation's
object list, sectors, landscape and players. They retain the game's search
criteria, layer rules and relative coordinates. Standalone startup loads
`FindObject.c` from the `System.ocg` beside the material group when present.
This supplies the standard `Find_*` and `Sort_*` helpers. A content root
without that file can still use criterion arrays and engine constants.

For example, an object can find the nearest loose item of a given type
within 80 pixels of its own position.

```c
var item = FindObject(Find_ID(item_type), Find_Exclude(this),
                      Find_NoContainer(), Find_Distance(80), Sort_Distance());
```

Standalone scripts can inspect objects with `GetID` and `GetMass`, create
items with `CreateContents`, inspect membership with `Contained`, `Contents`,
`ContentsCount` and `FindContents`, and move items with `Enter`, `Exit` and
`Collect`. Collection checks the target's `RejectCollect` callback. Direct
entry checks `RejectEntrance` and containment cycles. The presentation
host receives container changes after membership and mass updates, before
script callbacks can move the item again.

`SimulationStep.ScenarioSearchesAndTransfersContents` checks relative
searches, distance ordering, team and owner filters, and cycle rejection.
It restores a checkpoint before a timed transfer. Both worlds check
rejected and successful collection, ownership, controller, mass and callback
order. Restoring membership emits no extra entry event. State digests match
for the next 20 ticks.

### Phase 14 scripted movement and commands

Standalone startup loads `Action.c` from the same system group when present.
Definitions can use the standard `Action` prototype and procedure constants
in their action maps. Scripts can set position, linear and angular velocity,
rotation, direction, action, phase and targets. Action sound changes go to
the presentation host. The game host starts and stops the sound, while the
test host records the transitions.

Standalone scripts can queue `MoveTo`, `Wait` and `Call` through `SetCommand`,
`AddCommand` and `AppendCommand`. They can inspect and finish commands
with `GetCommand` and `FinishCommand`. Other named engine commands such as
`Acquire` return false in standalone mode. The game keeps its complete
command set. A movement command still needs an appropriate action procedure.

The object collection owns the pathfinder. Initializing sectors binds it to
that world's landscape and transfer zones, including after a checkpoint
restore. Command timing uses the collection's simulation clock. Scripts
can query `GetPathLength`, `PathFree`, `PathFree2`, `GetContact`, `GBackSolid`
and `GetMaterial`. The pathfinder rebuilds its search rays on each request.

`SimulationStep.ScenarioMovesAndResumesCommands` checks a path around an
obstacle and saves during a floating action with three queued commands.
It verifies that the restored call targets the restored object. Both
objects reach the destination, wait, switch to idle and land on a platform.
The test checks the impact callback and bottom contact and compares state
digests for 90 ticks after restore.

Further work includes save points during deferred object removal and
broader coverage of player controls. Shared script container
cleanup, rendering and network sessions still need review before concurrent
games can be supported.

### Remaining dependencies during a tick

`C4Simulation.cpp` and `C4GameObjects.cpp` have no direct matches. The
[standalone tick test](#standalone-tick-test) runs `Step` without a game
or application. The following paths limit which worlds it can simulate.

1. **Terrain.** `C4Simulation` binds the landscape to its material and
   texture maps, movers, particles and the scenario's realism settings.
   These references survive `C4Landscape::Default` so edits and reactions
   between ticks use the same world. Each tick passes the clock and weather
   to the landscape. The scan reads live temperature at material boundaries,
   then the sky reads wind and relights use the 35-tick phase.
   Movers receive the landscape and materials on each call because savegames
   store mover records as raw bytes. Keep both reverse passes, the reaction
   order (below, left, right) and the two transfer draws in order.
   Particles, movers and terrain insertions enter `C4MaterialMap::React`
   with the landscape and a `C4MaterialContact`. The moving pixel's position,
   velocity and material are references. Target coordinates and material are
   snapshots. Custom reactions check their event mask before any slide or
   splash. Smoke runs synchronously through the map's script engine. Sound
   delivery is optional, but the synchronized draw that selects it must
   still run. The standalone map editor supplies its own script engine.
   `tests/C4SimulationTest.cpp` exercises conversion, script velocity
   precision and instability propagation without a game. Terrain draws and
   trace events use the simulation's stream and recorder. Script execution
   internals and renderer invalidation still depend on shared state.
   Each material map resolves its own system materials during
   `CrossMapMaterials`. Its texture map uses that same map for entry
   initialization, default textures and tunnel backgrounds. Adding a
   texture refreshes only landscapes bound to that texture map.
2. **Object lifetime.** `C4Object::Execute` runs actions, movement, effects,
   life, animation and menus. Earlier callbacks can remove the object.
   New and restored objects use their owning collection for removal,
   deactivation, reactivation and cleanup. The inspection probe removes an
   object during activation and repeats the request during destruction.
   The owning collection supplies the clock for life updates. Object list
   notifications go through the presentation interface, and sector and
   object flag changes use the landscape's trace recorder.
   Gravity, motion bounds, terrain flags and impact callbacks use the
   object's own landscape, clock and material map. Moving masks search
   the owner's sectors for passengers. Shape attachment and flight
   queries use the owning landscape. Menus and the acquisition command
   still reach shared services.
3. **Players and scripts.** Each player uses its roster for team membership,
   hostility, scenario settings, definitions and the simulation clock.
   A crewless script player can join, execute and leave without a game.
   Terrain searches, crew placement and local controls still
   reach shared services. Some native functions still use the active game,
   and script engines share a string table.

Leave drawing calls in the renderer. For example, 29 application lookups
in `C4ObjectGraphics.cpp` access the draw device. Moving these behind a new
interface would still require a graphics context. Keep the tick free of
rendering work and preserve the current ordering of script-visible changes.

### Running regression checks on a shared machine

Set `OC_TEST_JOBS=1` to serialize independent engine runs in the scenario,
checksum, replay and savegame runners. This cap also applies when a higher
`--jobs` value is requested. Run CTest with `-j1`. Multiplayer still requires
a host and clients at the same time. Run it separately.

The scenario runner checks explicit script failures as well as engine exits,
expected errors and deterministic values. For suites that report a final
result, require the success message so a short or interrupted run cannot
silently skip assertions. Run `tools/ci_script_inspection.py build --mode editor`
under Xvfb on Linux with a Qt-enabled client to exercise cached definition
paths and GL cleanup on shutdown.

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

### Synchronized randomness and recording

Each simulation owns a `C4RandomStream`. Terrain, material reactions and
weather consume that stream in execution order. A zero range consumes no draw.
A range of one still advances the generator, including when evaluating a
constant scenario value. Reseeding resets the count and leaves the observer
attached. Sync checks read the count and state digests peek at the next two
outputs without advancing or recording.

`C4Game` binds legacy `Random` and `FixedRandom` calls to its stream for the
game's lifetime, including startup and section changes. Nested scopes restore
the previous binding. Standalone tools use the fallback stream. The binding
is process-wide, so concurrent games still need explicit inputs in remaining
object and script paths. Unsynchronized visual randomness stays separate.

The clock and weather tests in `tests/C4SimulationTest.cpp` use a local stream
without an application. `tests/C4RandomTest.cpp` covers nested bindings,
observer isolation and reseeding. For a compatibility check, record a DebugRec
before changing draw or event order and play it with the rebuilt server.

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

After loading, pass the destination `C4GameObjects` to `DenumeratePointers`.
Objects supply their own collection for containment, action and layer
references, commands, graphics overlays and mesh instances. The player
roster supplies it for crew, cursors and message callbacks. Mesh traversal
forwards the collection to animation providers and attached meshes. Only
the engine callbacks look up objects. Command script values use the same
destination world's `C4ValueNumbers`.

`C4ObjectList` keeps the saved numbers until resolution. Saving again in
that interval preserves the numbers. Resolution appends the available
objects in saved order and discards the pending list. Missing numbers
leave individual references empty and are skipped in lists.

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
- After command-line parsing, `ConfigureDebugRecording` connects the
  simulation trace to the game's control object. Random draws, script calls,
  frame markers and terrain events reach that receiver synchronously.
  `C4DebugRecOff` scopes nest on one trace, and reaching the end of playback
  silences only that trace until its receiver is reconfigured. Disconnect
  producers before destroying the game. C4Record owns the packet format.
  Legacy object and control paths still use `AddDbgRec` on the active game.
- The interpreter owns its optional debugger and releases it on script engine
  clear. The engine provides the TCP implementation. A script host can supply
  a C4ScriptDefinitions registry for includes, appends and definition callbacks,
  or pass a null registry for standalone execution.
- The caller of RegisterParentFolders supplies the operation for opening the
  outer group. Only the game needs to know about application search paths.

## Script execution and callbacks

The application owns the script engine. C4Simulation borrows that engine
for the lifetime of the world. The material map, object collection and
global and scenario effects all use the same engine. A tick cannot supply
a different engine. Player joins, departures, wealth changes and relaunches
broadcast through the object collection. Call goals, rules and environment
objects in list order before the scenario. A rejection stops both the
remaining object calls and the scenario callback.

A script function uses the engine that registered it for lookup, execution
and removal. Its interpreter reads that engine's globals and call stack.
Legacy compiler helpers and native callbacks still use Active(). A scoped
activation restores the previous engine after nested calls and exceptions.
This supports nested execution on one thread. It does not isolate parallel
games or replace the shared string table. The nested engine tests in
`tests/DirectExecTest.cpp` also check that error handlers detach from their
original engine.

### Numbered property lists

Each script engine owns a `C4NumberedPropLists` registry for its simulation.
Objects take the registry from their object collection. Effects and map layers
capture the executing script engine's registry at construction. Each entry
keeps its registry until destruction, even when another world is active.
The engine must outlive the objects, effects and map layers registered with it.

The savegame field `ObjectEnumerationIndex` and the binary format for
numbered references are unchanged. `C4ValueNumbers` retains the registry
for the load so deferred references resolve in the correct world. Section
loads temporarily remove surviving entries from that registry, then give
them fresh numbers above the loaded range. The synchronization check and
DebugRec read the same counter used to allocate objects.

### Native simulation functions

`AddBoundFunc` stores a callable with the registered script function.
The bound C++ state stays out of the script parameter list. Use references
to stable components and clear the script engine before destroying those
components. Player queries and score changes use the roster. Coordinate
wrapping, dimensions, gravity, pixel queries, path checks and flight prediction
use the owning landscape. Texture and material queries use its simulation's
maps. These bindings also apply to calls made between ticks. Local wind
needs the calling object's position and a landscape lookup.

During a tick, `Step` selects the simulation's script engine, material map,
texture map, landscape and synchronized random stream for legacy callbacks.
Scope exit restores the previous selection. Texture updates visit each
landscape's permanent registration once, even during nested activation.

The game registers `Random` with its simulation stream. Tools that omit the
stream keep the existing random scope behavior. The game and standalone
test share `InitSimulationFunctions` for the frame counter and weather.
Temperature, season and climate changes notify the host immediately after
clamping. The graphical host updates the season colours.

Run `tests --gtest_filter=SimulationScript.*` from the directory containing
the test executable. The fixture links C4Script, advances the production
clock and weather, and checks a callback while another engine and random
stream are active. It needs no game, application or renderer.

### Standalone tick test

Build and run the test from the repository root with GoogleTest enabled.

```sh
cmake --build build --target simulation_step_test --parallel 2
ctest --test-dir build -R '^simulation_step$' --output-on-failure
```

`tests/C4SimulationStepTest.cpp` links the console engine's compiled objects
without its entry point. It creates a 128 by 96 pixel landscape in memory
with `C4Landscape::InitEmpty`, initializes the object sectors and adds one
static object. It runs 1,000 calls to `C4Simulation::Step` without creating
a game or application. Object, global and scenario timers check their order
relative to each other and the weather update. Removal invalidates the
object handle immediately at frame 70. The collection unlinks the object
at frame 255.

The fixture joins a script player with scenario setup and automatic
elimination disabled. A second join at capacity must leave the roster
unchanged. Scenario effects award points twice. The test checks
the player's identity and score from script, verifies 28 production ticks,
then removes the player without broadcasting gameplay callbacks. It checks
the host notification order and verifies that script queries see an empty
roster after removal.

`FallsThroughRemovedPlatform` creates a material with a
script impact callback and two platforms one pixel thick. A fully constructed
object falls far enough in one tick to pass through the upper platform if
collision checks skip intermediate pixels. Both bottom vertices must hit
the platform and the object must stop above it. After the test clears those
pixels, the object resumes falling on the next mobility cycle and lands on
the lower platform. An empty landscape with zero gravity is active
between ticks during both falls.

The two `LiquidStep` tests use a pool of unstable liquid with no conversion
reactions. A light object falls through the surface, slows, rises and loses
upward speed near the surface. Draining its column tests the next material
sample and the transition out of liquid. The heavier object enters the pool
through `UpdateInLiquid`. Rechecking it while submerged must not splash
again. Two surface pixels become airborne particles, and the next tick
processes their drift and the neighboring material movers.

Liquid probes, buoyancy and extraction use the object's own landscape.
Bubble placement and particle velocities draw from its random stream.
Bubble creation runs synchronously through the lifecycle callback because
it can invoke scripts before the next liquid check. The presentation host
receives the sound request after the splash. The fixture records both
requests without loading bubble definitions or audio.

Each landscape tracks its own solid masks in creation order. Temporary
removal for saves and terrain updates walks the list backwards. Restore
in forward order so overlapping masks cover the same pixels as before.
Moving a platform checks the destination against the owning landscape
and uses the simulation frame to avoid carrying a passenger twice.

`MovingPlatformCarriesPassengersAndRestoresTerrain` checks a free passenger,
a blocked passenger, scripted contact queries, overlapping masks and terrain
restoration with a second landscape active between ticks. The two landscapes use
different material and texture maps. Pixel 1 is a solid vehicle in the
first and a one-way vehicle in the second. The test also adds pixel 6
at runtime as rock in one landscape and water in the other, then checks
both density tables.

`AlternatingWorldsMatchIsolatedTicks` runs two worlds separately for 40
frames each, then recreates them and alternates their ticks. Their floor
heights, gravity and random seeds differ. Every frame compares the clock,
falling object's position and speed, a script timer's running total, and
the random stream's draw count and fingerprint against the isolated run.
The script also checks flight, path and material queries between ticks
while the other landscape is active. A line must bend only over the higher
floor, and a transfer zone must choose an entry point above its own floor.
The two simulations also reuse the same object and effect numbers. The
test checks script lookup, binary reference loading and removal in one
world while the other retains its entries. Each frame compares both IDs and
the enumeration counter with the isolated run. The string table remains
shared. These tests cover sequential execution on one thread.

`RestoresNativeReferencesInTheDestinationWorld` reads one binary list,
command, action target, handle and animation provider into two simulations
without a game. The second world lacks the third object and moves the first
at a different speed. The test checks list order, missing references, the
bytes written before resolution, command targets and the animation update.
This exercises reference restoration after object creation. The
[checkpoint test](#phase-9-simulation-checkpoints) also loads complete
object records using the destination definitions.

`SectionLoadRestoresOnlySurvivingEntries` shelves 32 entries, destroys one
and inserts an entry for the loaded section. It verifies that the surviving
entries regain distinct numbers above the new section's range.

The fixtures report script diagnostics through GoogleTest. They do not
exercise starting crew placement, local input or rendering.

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

C4GameObjects owns the active and inactive lists. Each object receives its
collection before initialization or deserialization. The collection binds
presentation, transfer zones and the game's full cleanup callback. Passive
deactivation clears only transfer zones after removing particles, the solid
mask and light. Full deactivation also breaks containment and clears references.

Explicit activation and removal of an inactive object both restore
membership in the main list.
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
After the script stack is cleared, C4GameObjects removes foreground links,
releases targeted messages while handles still resolve, invalidates the
handles and detaches command owners before sweeping both lists.
Sound cleanup precedes player cleanup, input and GUI cleanup follows it, and
light removal runs after effects. C4ObjectPresentation lets shared object code
request light removal, initial audibility, particle cleanup and birthday
notifications from the game.

Run `python3 tools/ci_savegame.py build` to exercise activation, inactive
removal, and both deletion and ejection of contents before and after reload.

## Player ownership and session services

C4Simulation binds the player list to its objects, definitions, landscape
and clock. The game supplies the live scenario, session parameters and
C4PlayerHost. These references survive a scenario section change. Each
player receives its roster before initialization, including when restoring
hostile player numbers from a savegame.

The session assigns player IDs and prepares teams before passing the packet
to `C4PlayerInfoList::MergeInfo`. A standalone caller can supply a prepared
packet directly. The roster records join and departure frames from its own
clock. The host supplies control definitions for the player's lifetime and
can omit the menu and network statistics. The game host still constructs a
menu for every player and forwards sound modifier changes to the mixer.

Starting wealth, coordinates and placement use the simulation's random
stream. Evaluate zoom once per explicit axis, X before Y, then draw missing
coordinates after checking team slots. Search occupied slots cyclically
without changing the player's stored position during the search. If every
slot is taken, keep the preferred slot. The PlayerStart tests in
`tests/C4SimulationTest.cpp` exercise these rules without a running game.

Pass the roster explicitly to ownership changes,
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

C4PlayerHost supplies the startup player count, elapsed game time, pause
requests, join completion, viewport cleanup, network state for filename checks
and replay state for control selection and retirement. ValidPlr and Hostile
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
