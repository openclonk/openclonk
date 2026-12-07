# NPC dialogue and transactions

[Task router](../AGENTS.md)

Read when an NPC talks, offers choices, sells goods or starts a quest. Prerequisites: [custom objects](custom-objects.md), [callbacks](callbacks.md). Follow [testing](testing.md) for interaction and duplicate-transaction checks.

- Use the existing `Dialogue` helper rather than building another interaction menu for ordinary conversations. Attach it to an NPC with `npc->SetDialogue("Name", true)`; the boolean requests the attention indicator.
- Put scenario-specific dialogue functions in `System.ocg/DlgName.c` with `#appendto Dialogue`. `Dlg_Name_1`, `Dlg_Name_2`, etc. run in the Dialogue object's context and receive the interacting Clonk. The helper advances progress before invoking the function.
- Use `MessageBox` options as `[label, handler]` pairs and `SetDialogueProgress` to choose the next stage. Verify the positional parameters against the actual helper; generic GUI or JavaScript click handlers are not interchangeable.
- Store text in the scenario's `StringTblUS.txt`; provide matching keys for every `$Key$`. The speakers and player audience matter in multiplayer.
- Let dialogue collect intent; keep inventory/wealth/world mutations in a scenario or domain function. Re-check distance, eligibility, inventory and already-completed state at transaction time, even if the previous dialogue page checked them.
- Consume only accepted goods; preserve tools and unsupported items. Distinguish payment tokens from mineable resources if both use the same native definition. Mark completion before emitting a one-time payout.
- Test opening, branching, canceling, reopening, repeat payment, insufficient funds and two participants. For local single-player prototypes, say which cases remain untested.

Minimal branching example (`System.ocg/DlgGuide.c`):

```c
#appendto Dialogue

func Dlg_Guide_1(object clonk)
{
    MessageBox("$GuideHello$", clonk);
    return true;
}

func Dlg_Guide_2(object clonk)
{
    var options = [["$GuideHint$", "Dlg_Guide_Hint"],
                   ["$GuideBye$", "StopDialogue()"]];
    MessageBox("$GuideChoose$", clonk, clonk, false, nil, options);
    SetDialogueProgress(1);
    return true;
}

func Dlg_Guide_Hint(object clonk)
{
    MessageBox("$GuideHintText$", clonk);
    SetDialogueProgress(2);
    return true;
}
```

Create a native `Clonk` NPC, set its name, then call `npc->SetDialogue("Guide", true)`. Add the five referenced translation keys. NPC immortality, allegiance, inventory and movement are separate explicit decisions.

## Examples worth adapting

- [Dialogue implementation](../../../planet/Objects.ocd/Helpers.ocd/Dialogue.ocd/Script.c): creation, lookup, progress, sections, stopping and message routing.
- [Crash merchant](../../../planet/Missions.ocf/Crash.ocs/System.ocg/DlgMerchant.c): purchase branches and repeated eligibility checks; read the transaction code critically rather than assuming every historical example is perfect.
- [Treasure Hunt Tarzan](../../../planet/Missions.ocf/TreasureHunt.ocs/System.ocg/DlgTarzan.c): dialogue tied to movement/effects.
- [City Life merchant](https://github.com/SvenTwo/openclonk_scenarios/blob/main/city_life/gameplay/System.ocg/CityMerchant.c) and [sale implementation](https://github.com/SvenTwo/openclonk_scenarios/blob/main/city_life/gameplay/Jobs.c): native resource sale and dropped payment.

The helper also has scenario fallback callbacks with different arguments (`dialogue, clonk, target`). Prefer one routing style and inspect `Interact` before mixing scenario callbacks with `#appendto Dialogue` functions.
