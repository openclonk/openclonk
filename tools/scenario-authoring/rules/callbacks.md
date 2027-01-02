# Callback routing: engine versus library

[Task router](../AGENTS.md)

Read when deciding where a behavior belongs or diagnosing a callback that never fires. Prerequisites: [scripting](scripting.md). Next: [effects](effects.md), [dialogue](dialogue.md), [custom objects](custom-objects.md).

- First identify the caller. A name that looks like a callback may be a convention implemented by `Objects.ocd`, not an engine event. Find both its invocation and a working implementation.
- Do not confuse scenario `Initialize()` with object `Initialize()`. Object `Construction()` runs at creation; object `Initialize()` runs when fully constructed. `Definition()` configures definition properties before they are frozen.
- Scenario `InitializePlayer(proplist player, ...)` runs after that player's initial crew placement. Use the supplied proplist for each joining player. Use player.ID for round history. `InitializePlayers()` concerns the initial batch of players.
- In included/appended scripts preserve inherited lifecycle behavior unless replacement is intentional. Callback return values can veto operations: check the contract before always returning true.
- Make reward/completion handlers idempotent. Record completion before spawning payment or calling other code that may re-enter the handler. Test repeated calls and removed targets.
- Use `GameCall` for a scenario function; use `GameCallEx` for the engine's scenario/goal/rule/environment broadcast. Do not broadcast a transaction and accidentally pay once per recipient.
- Effects need their own dispatch context; see [effects](effects.md). A correctly spelled callback in the wrong scope is still wrong.

## Engine callbacks

Use the complete [scenario callback table](../../../docs/sdk/scenario/script.xml) and [object callback table](../../../docs/sdk/definition/script.xml) for signatures and veto behavior.

| Callback | Scope / purpose | First check |
| --- | --- | --- |
| `Initialize`, `InitializePlayer`, `InitializePlayers` | Scenario startup / joining players | Crew exists; definitions and placements are ready |
| `RemovePlayer`, `RelaunchPlayer` | Scenario player removal / impending elimination | Existing relaunch rules may already handle this |
| `Definition`, `Construction`, `Initialize`, `Destruction` | Object definition and instance lifecycle | Full-size initialization versus initial creation |
| `Hit(xdir, ydir)`, `Hit2`, `Hit3` | Object landscape/fast collection impact | Speed precision **100**, unlike default Get/Set direction precision 10 |
| `ContactBottom`, `ContactLeft`, etc. | Landscape contact | [Contact convention](../../../docs/sdk/definition/cnat.xml); enable `ContactCalls` and suitable vertex CNAT flags; not every contact is a high-speed `Hit` |
| `RejectCollect`, `Collection2` | Container's collection lifecycle | Veto versus post-collection notification |
| `RejectEntrance`, `Entrance`, `Departure` | Entering object's container lifecycle | Which object owns the callback and whether it may be removed |
| `Death(killed_by)` | Living object death | Preserve included death behavior; killer is player attribution, not necessarily a killer object |

## Library callbacks and concrete call sites

| Event | Actual implementation to inspect | Example / implication |
| --- | --- | --- |
| `OnClonkCreation`, `OnClonkRecruitment`, `OnClonkDeRecruitment`, `OnClonkDeath` | [Clonk Generic](../../../planet/Objects.ocd/Clonk.ocd/Generic.ocd/Script.c) broadcasts with `GameCallEx` | Scenario can track native Clonks without globally appending every death handler |
| `OnConstructionFinished(building, by_player)` | [ConstructionSite](../../../planet/Objects.ocd/Structures.ocd/ConstructionSite.ocd/Script.c), `StartConstructionEffect` | Native construction calls it after its construction schedule; arbitrary `CreateObject` is not the same path |
| `ControlUseStart`, `ControlUseHolding`, `ControlUseStop`, `ControlUseCancel`, `RejectUse` | [ClonkControl](../../../planet/Objects.ocd/Libraries.ocd/ClonkControl.ocd/Script.c) | [Balloon](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Balloon.ocd/Script.c), [Pickaxe](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Pickaxe.ocd/Script.c) |
| `IsFulfilled`, `GetDescription` | [Goal library](../../../planet/Objects.ocd/Libraries.ocd/Goal.ocd/Script.c) | [Wealth goal](../../../planet/Objects.ocd/Goals.ocd/Wealth.ocd/Script.c), [ScriptGoal](../../../planet/Objects.ocd/Goals.ocd/ScriptGoal.ocd/Script.c) |
| `OnPlayerRelaunch`, `RelaunchPosition`, relaunch counts | [Relaunch rule](../../../planet/Objects.ocd/Rules.ocd/Relaunch.ocd/Script.c) | Configure the rule instead of writing an unrelated second respawn system |
| `Dlg_Name_1`, named branches | [Dialogue](../../../planet/Objects.ocd/Helpers.ocd/Dialogue.ocd/Script.c) | [Dialogue procedure](dialogue.md) |
| `SaveScenarioObject(props)` | [editor save implementation](../../../planet/System.ocg/SaveScenario.c) | [Saving procedure](saving.md) |

Search callers with `rg 'GameCallEx\("|GameCall\("' planet` and narrow to the relevant library. Search engine functions in `src/game/C4GameScript.cpp` and `src/object/C4ObjectScript.cpp` when SDK signatures disagree; e.g. this checkout's `Kill` implementation has a legacy object parameter, so do not guess from modern-looking invocation syntax.
