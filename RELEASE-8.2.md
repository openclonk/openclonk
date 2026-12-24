# OpenClonk 8.2 maintenance branch

This branch starts at stable-8 (`f8136fcbc`). Its original engine sources and
game data match v8.1. Keep gameplay, script APIs, data formats and network
behavior compatible when selecting backports.

## Versioning

In Version.txt, C4RELEASE1 and C4RELEASE2 identify the application, packages
and updates. C4VERSIONEXTRA marks development builds. Clear it to FALSE when
preparing a final release. Keep C4XVER1 and C4XVER2 at 8 and 1 for the
network handshake, server browser, scenario checks, saves and script constants.

## Linux build and tests

Use CMake 3.16 or newer, a C++17 compiler, SDL 3.2 or newer and GLEW.
The SDL frontend and gamepads use SDL3 directly. Install OpenAL Soft and
Vorbis for audio. PCM WAV files are read directly. The optional editor needs
Qt 6.2 or later with OpenGLWidgets. Disable it with `-DENABLE_QT_EDITOR=OFF`.
Use system zlib, libpng and libjpeg-turbo. A bundled TinyXML-2 is used
when no system CMake target is available.
Install GoogleTest and GoogleMock for the test targets.

```sh
cmake -S . -B build82 -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build82 --target openclonk openclonk-server c4group c4script
cmake --build build82 --target tests aul_test StdMeshMath
ctest --test-dir build82 --output-on-failure
git diff --exit-code v8.1 -- planet
```

For a development checkout, link build82/planet to ../planet. For a headless
build configure a separate directory with `-DHEADLESS_ONLY=ON` and omit the
openclonk target. Link-time optimization is opt-in with `-DENABLE_LTO=ON`.

## Asset loading and archive checks

The graphical client predecodes up to three landscape PNG or JPEG textures
at a time. Reading groups, uploading to OpenGL and registering textures
stay on the main thread in the original order. The worker queue limits each
encoded input to 4 MiB and decoded image to 4 megapixels. Larger images
load serially. No simulation or C4Script work runs on these workers.

Compare the original and current c4group binaries using the same inputs.
The check covers both gzip signatures and cross-version extraction.

```sh
python3 tools/compare_group_formats.py /path/to/8.1/c4group build82/c4group
```

## Rendering and compatibility checks

The graphical client uses a separate render clock. In the Graphics section
of the configuration, VSync defaults to 1 and MaxFPS to 0. A positive MaxFPS
caps drawing. With both values set to 0 drawing is uncapped. The game clock
still defaults to 26 ms per tick, and the dedicated server uses its 8.1 timer.
The FPS display counts rendered frames.

To compare simulation events, play the same 8.1 recording with each binary
using separate user directories and the same game data. Pass
`--debugrecwrite=/absolute/path/to/trace.bin` with a different path for each
run. Close both games after the desired number of frames. These files can
grow quickly. Compare traces on the same architecture with matching debug
record options.

```sh
python3 tools/compare_replay_traces.py reference.bin candidate.bin --frames 200
```

The comparison includes loading events and stops at the requested end-of-frame
marker. A shorter recording or a differing packet fails the check.

Stock 8.1 compares the multiplayer revision literally. Compatible 8.2 builds,
including development builds, advertise the v8.1 simulation revision
(`5c6fadfb266d`) in the client core. Local logs retain the build revision.
Unknown peer revisions still trigger a warning. Remove the mapping in
`src/network/C4NetworkRevision.h` before changing simulation behavior or
shipping a divergent fork. The revision check cannot detect changes in a
build that still advertises the same baseline.

## Before release

- Compare long 8.1 recordings on both engines, checking synchronized state
  through the final frame. Include landscape changes and scripted scenarios.
- Host mixed 8.1 and 8.2 games in both directions and test late joins.
- Load saves from each version in the other, resume play and compare results.
- Test optimized builds on Linux, Windows and macOS, including sound, the
  editor, viewport closure, shader reload and displays without multisampling.
