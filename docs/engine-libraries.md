# Engine library dependencies

The client and headless server link `libopenclonk`, which links `libc4script`,
which links `libmisc`. Each target inherits its lower layers through CMake.
The standalone script runner and map editor start at `libc4script`. The group
utility starts at `libmisc`.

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
