# Embedding a simulation

The experimental `openclonk-simulation` CMake target provides a C++ interface
to the headless simulation. The caller supplies its own main function. No
application startup, window, network session or player profile is required.
The static target shares engine code with the server and still needs the
engine libraries and their runtime dependencies. Use the CMake target to
carry those dependencies into the link.

The [verification record](simulation-sdk-progress.md) lists the Windows
checks and the scope of each result. The SDK runs a subset of native
content. Check the content boundary below before selecting a scenario.

See the [Python guide](simulation-sdk-v2.md) for process-based control
and the [architecture review](simulation-sdk-review.md) for the scope of
the experimental SDK and its remaining dependencies.

## Build and link

Configure a native OpenClonk build with the usual dependencies. The target
is available with HEADLESS_ONLY enabled and also in desktop builds. Web and
group-tool-only builds exclude it. From the repository root in an existing
single-configuration build, build the example with

```sh
cmake --build build --parallel 2 --target simulation-example
```

The example accepts the path to the unpacked planet directory as its only
argument. It also builds as a separate CMake project. This checks that the
consumer needs only the public include directory and the SDK target. The
engine subdirectory supplies its own build dependencies. It skips engine
test discovery and packaging when embedded.

```sh
cmake -S examples -B build/sdk-consumer -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/sdk-consumer --parallel 2 --target simulation-example
```

With vcpkg, pass the toolchain file and set `VCPKG_MANIFEST_DIR` to the
absolute path of the OpenClonk checkout when configuring the example.
The [consumer project](../examples/CMakeLists.txt) accepts a different
checkout through `OPENCLONK_SOURCE_DIR`. To embed the SDK in your own
project, add it as a subdirectory and link the public target.

```cmake
set(HEADLESS_ONLY ON CACHE BOOL "Build the headless engine")
add_subdirectory("/path/to/openclonk" engine EXCLUDE_FROM_ALL)
add_executable(my-simulation main.cpp)
target_compile_features(my-simulation PRIVATE cxx_std_17)
target_link_libraries(my-simulation PRIVATE OpenClonk::Simulation)
```

The [example](../examples/simulation.cpp) includes only the
[public header](../include/openclonk/Simulation.h) and standard headers.
The SDK has no standalone install package yet.

## Run and restore

Construct a world with the scenario path, Material.ocg path and a 32-bit
seed. Use absolute paths if the working directory might change. Keep the
content unchanged while using checkpoints. For example, with `root` set to
the planet directory as a std::string, the following code creates two
worlds from the same frame.

```cpp
openclonk::Simulation world(root + "/Tests.ocf/LocalDefsOnly.ocs",
                            root + "/Material.ocg", 42);
int blue = world.join("Blue", 0x1122ff);
int unit = world.spawn("Clonk", 30, 30, blue);
world.paint(10, 10, "Earth");
world.step();
auto saved = world.save();
if (!saved) throw std::runtime_error("Checkpoint unavailable");
openclonk::Simulation copy(saved);
world.step();
copy.step();
if (world.digest() != copy.digest()) throw std::runtime_error("Divergence");
```

- Call all SDK operations on one thread. Alternate worlds sequentially.
  Each step advances one simulation frame. There is no wall-clock loop.
- Checkpoints are opaque in-process values. A pending object removal can
  prevent capture until the engine sweeps deleted objects. Resume loads
  the same content and restores the roster without replaying new joins.
- Compare digests at the same frame. They cover object state, motion,
  players and crew, terrain, random stream and lifecycle data. They do
  not hash every script variable or particle. Check gameplay outcomes too.

## Players, objects and terrain

`join` creates a script player and returns a zero-based player number. The
new-join callback receives the map center as its suggested position. The
SDK does not place the default settlement or read local user profiles.
Scenarios may create crew in InitializePlayer. Otherwise use `spawn` with
a player number and then `recruit` with a crew-capable definition.
LocalDefsOnly's small Clonk fixture is a static object.

Object numbers are local to the world. `crew(player, index)` and
`container(object)` return zero for an absent member or container.
`enter` requests admission through the object's engine callbacks.
`moveTo` installs a movement command. Arrival depends on the object's
actions and the terrain. Use `position` after stepping to check progress.

Coordinates use landscape pixels. `paint` replaces one foreground pixel
with a material's default texture and preserves the background. An empty
string clears the foreground. An unknown material or out-of-range write
returns false. An out-of-range `material` read throws. Invalid loads and
failed creation throw exceptions. Discard a world after a script error.

## Content boundary

Use trusted native content. The loader supports generated terrain and has
experimental bitmap support for legacy Map.bmp and paired MapFg.bmp and
MapBg.bmp. Local definitions and selected explicit modules use the
standalone script bindings. Only selected System.ocg helpers are loaded.
The complete default Objects.ocd pack, scenario-local system overrides,
Map.c, Objects.c, exact landscapes and disk savegames are outside the
current loader. Unsupported startup files and unresolved calls can cause
loading to fail. Rendering and sound have no visible or audible output.

## Verification

In the main checkout with GoogleTest and GoogleMock enabled, build all
registered simulation checks and run serially. CMake also registers the
worker, gameplay and optional example tests when it finds Python 3.8+.
Use `ctest --test-dir build -N -R "^simulation_"` to check discovery.

```sh
cmake --build build --parallel 2 --target simulation-tests
ctest --test-dir build -j1 --stop-on-failure --output-on-failure -R "^simulation_"
```

The [public API tests](../tests/SimulationSDKTest.cpp) exercise existing
content without opening an application window.

- PXSAndSmoke reads an authored bitmap and runs scheduled lava emission.
  The world is destroyed with a pending script effect.
- OCTier creates four scripted actors, joins a player, recruits crew,
  puts a passenger inside a moving actor and compares 90 resumed frames.
- LocalDefsOnly exercises two owners, source destruction, a rejected
  load, independent terrain edits and out-of-order world destruction.
- The issue1263 fixture creates a line object and steps ten frames.
  This checks simulation behavior only. It does not test drawing.
