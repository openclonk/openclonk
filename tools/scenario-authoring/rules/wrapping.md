# Wrapping and planet coordinates

Read for all object work and for scenarios using wrapping or planet mode.

- In `Scenario.txt` under `[Landscape]`, enable `WrapX=1`, `WrapY=1`, both, or neither. `Planet=1` forces horizontal wrapping only. Physics stays rectangular. Check `LandscapeWrapX()` and `LandscapeWrapY()` only when behavior depends on an edge.
- Ordinary objects wrap automatically on creation, movement and `SetPosition`. Use `NormalizeX/Y` for stored world coordinates. Use standard searches such as `Find_Distance`, `Find_InRect` and `Sort_Distance` without scanning extra copies.
- Between world points, use `WorldDeltaX/Y(from, to)`, `WorldDistance`, `ObjectDistance` and `WorldAngle`. Keep `Distance` and `Angle` for local vectors. For attached direction indicators use `SetVisualTarget(x, y)` so each viewport handles projection.
- `ControlUse*` receives a local vector. Preserve its direction even beyond half a map. Use `AimAngle(x, y)` where available or `Normalize(Angle(0, 0, x, y), -180)`. Forward all extra `PlayerControl` arguments. With `GetAimX/Y`, pass the synchronized center for flat clicks and omit it for nearest-target AI. Never read local camera state in synchronized logic.
- Test both directions across each enabled seam, including a zoomed-out view with repeated copies. See `Tests.ocf/WorldWrap.ocs` and `Tests.ocf/Planet.ocs`.
