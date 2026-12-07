# Goals, player rules, combat and economy

[Task router](../AGENTS.md)

Read when a prototype needs a playable loop rather than just scenery. Start with [discovery](discovery.md), then [callbacks](callbacks.md). For NPC offers read [dialogue](dialogue.md); for persistence read [saving](saving.md).

- State the loop, completion/failure condition and restart behavior explicitly. An open sandbox can deliberately have no victory condition; do not invent one silently.
- Reuse native goals and rules first. Inspect how a goal counts **all players**, a team, or a single owner before choosing it. A wealth goal is not automatically “the first player to reach this amount wins.”
- For a race to a flag, use `Goal_Parkour` with `SetStartpoint(x, y)` and `SetFinishpoint(x, y)` in landscape coordinates. The goal creates the flags, handles crew spawning and respawning, and marks the round won on a valid finish. Give respawn equipment in the scenario's `OnPlayerRespawn(plr, checkpoint)` callback. See [Bristle Ridge](../../../planet/Parkour.ocf/BristleRidge.ocs/Script.c) and the [Parkour goal implementation](../../../planet/Objects.ocd/Goals.ocd/Parkour.ocd/Script.c).
- To let a finish recording play before the results screen, start it in the scenario's `OnGoalsFulfilled()`, schedule `GameOver()`, and return `true` to take over the default end sequence. See [Goal library](../../../planet/Objects.ocd/Libraries.ocd/Goal.ocd/Script.c) and [Treasure Hunt](../../../planet/Missions.ocf/TreasureHunt.ocs/Script.c).
- Place goals/rules once. Avoid creating one shared goal per joining player. Configure each player's crew/knowledge in `InitializePlayer` and handle late joiners deliberately.
- Configure the existing relaunch rule when respawning is wanted. Choose inventory transfer, cost/free crew, initial relaunch and spawn placement; do not silently combine two respawn systems.
- A Clonk, an owner, a controller and a player are distinct concepts. `NO_OWNER` is not a human player; preserve correct killer/transaction attribution and use `GetPlayerByIndex` when iterating players.
- Use the native AI controller plus home/guard settings for simple guards. Test target acquisition and movement in the actual landscape; merely creating a sword-carrying Clonk does not prove it attacks.
- Distinguish a resource's item count, a stack's internal count and player wealth. Do not assume `ContentsCount` means resource units for every stackable definition.
- Make economic transactions atomic at the script level: validate → mark one-time state → consume accepted goods → pay exactly once. Do not let currency items be sold back as valuable ore unless that conversion is intentional.
- Let native construction handle site placement, components and completion where possible. Test the real construction path; directly calling a completion handler only tests that handler.

## Small native setups

Scenario initialization, with `Objects.ocd` loaded:

```c
var goal = CreateObject(Goal_Wealth);
goal->SetWealthGoal(100);
```

This existing goal checks every player. For a bespoke objective, create `Goal_Script` and call `Fulfill()` only when your explicit condition is met; consult its definition ID and script before copying.

A placed guard, using valid landscape coordinates:

```c
var guard = CreateObjectAbove(Clonk, 600, 500, NO_OWNER);
guard->CreateContents(Sword);
AI->AddAI(guard);
AI->SetHome(guard, 600, 480, DIR_Left);
AI->SetGuardRange(guard, 400, 350, 400, 200);
```

These coordinates are illustrative, not safe for an arbitrary landscape. Resolve ground and passage clearance first. Establish whether neutral NPCs, enemies and player-owned companions should use different targeting rules.

## Examples by task

| Task | Example / contract |
| --- | --- |
| Wealth objective | [Wealth goal](../../../planet/Objects.ocd/Goals.ocd/Wealth.ocd/Script.c) |
| Custom scripted completion | [ScriptGoal](../../../planet/Objects.ocd/Goals.ocd/ScriptGoal.ocd/Script.c), [Goal library](../../../planet/Objects.ocd/Libraries.ocd/Goal.ocd/Script.c) |
| Construction objective | [Construction goal](../../../planet/Objects.ocd/Goals.ocd/Construction.ocd/Script.c) |
| Native guard setup | [Tutorial05](../../../planet/Tutorials.ocf/Tutorial05.ocs/Script.c), [AI controller entry](../../../planet/Objects.ocd/Helpers.ocd/AI.ocd/Script.c) |
| Respawn configuration | [Relaunch rule](../../../planet/Objects.ocd/Rules.ocd/Relaunch.ocd/Script.c) |
| Construction knowledge | [SetPlrKnowledge](../../../docs/sdk/script/fn/SetPlrKnowledge.xml), [Constructor library](../../../planet/Objects.ocd/Libraries.ocd/Constructor.ocd/Script.c) |
| Stack-count behavior | [Stackable library](../../../planet/Objects.ocd/Libraries.ocd/Stackable.ocd/Script.c) |
| Tested project economy | [City Life jobs](https://github.com/SvenTwo/openclonk_scenarios/blob/main/city_life/gameplay/Jobs.c), [integration tests](https://github.com/SvenTwo/openclonk_scenarios/blob/main/city_life/gameplay/Test.c) |
