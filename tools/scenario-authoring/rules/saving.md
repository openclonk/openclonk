# Editor serialization and persistent state

[Task router](../AGENTS.md)

Read when custom objects have settings, references, progress or editor controls. Related: [custom objects](custom-objects.md), [effects](effects.md), [callbacks](callbacks.md).

- Distinguish editor-exported scenario setup from an in-progress saved game and from persistent player-profile data. Passing one save path does not prove the others work.
- Keep authoring sources separate from generated `Objects.c`. When the editor exports setup, custom settings must be reproduced in creation/property/setter calls, not merely left in live memory.
- Implement `SaveScenarioObject(props)` when default serialization does not capture your object's contract. Respect the inherited result; add setters in an order that satisfies dependencies.
- Use stable serialized values or supported object references. Do not assume a transient effect proplist, GUI handle, cached lookup or closure survives export.
- Expose meaningful setters and editor properties for authoring. Avoid exposing implementation bookkeeping as user-facing configuration.
- Reopen the exported scenario and check behavior, object counts and links. For mission progress also save during play, reload, and check rewards cannot be collected twice and effects are not duplicated.
- Do not modify the user's real player profile during automated tests; use an isolated copy/config. State unsupported persistence explicitly.

Pattern adapted from native objects:

```c
func SaveScenarioObject(proplist props)
{
    if (!inherited(props, ...)) return false;
    props->AddCall("BounceStrength", this, "SetBounceStrength", bounce_strength);
    return true;
}
```

This snippet assumes the object includes a serialization predecessor, has a `bounce_strength` property, and implements `SetBounceStrength`. For a new object without that contract, first read the base serialization rather than pasting the snippet blindly.

- [SaveScenario implementation](../../../planet/System.ocg/SaveScenario.c): serialization hooks, dependencies and property/call builders.
- [ConstructionSite serialization](../../../planet/Objects.ocd/Structures.ocd/ConstructionSite.ocd/Script.c): saving definition, orientation, attachment and uncancellable state through methods.
- [Dialogue serialization](../../../planet/Objects.ocd/Helpers.ocd/Dialogue.ocd/Script.c): target links and dialogue state.
- [Relaunch rule serialization](../../../planet/Objects.ocd/Rules.ocd/Relaunch.ocd/Script.c): rule configuration through setter calls.
- [Definition properties](../../../docs/sdk/definition/properties.xml): property behavior and inheritance.
