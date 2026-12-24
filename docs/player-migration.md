# Migrating player and team scripts

This change targets a major release. Migrate a copy of an unpacked scenario and its shared libraries together. Review the result in version control. Older savegames, replays and network peers use a different player identity format. Start new rounds with matching builds.

## Converting existing content

Both commands list affected files by default. Add `--write` to apply them once to old sources.

```sh
python3 tools/migrate_player_callbacks.py path/to/Scenario.ocs
python3 tools/migrate_scenario_starts.py path/to/Scenario.ocs
```

The first tool changes callback parameters, forwards references to inherited implementations, replaces simple player lookups and retains ID accessors where other code consumes integers. It is a source transformation. Check direct calls to callbacks, computed function names, strings passed to Schedule or eval, custom methods with engine names, shadowed names and scripts that mix API versions. Migrate hard-coded player zero to `GetPlayerByIndex(0)` if the intent was the first joined player.

The second tool converts player sections, vegetation, buried objects, animals and environment settings. Make sure each referenced definition exists in the loaded groups. Use `--exclude OldDefinition` only for an entry known to have been ignored by the old game. Old wealth settings were already ignored. Review scenario sections separately and keep shared start settings on the main scenario.

## Choosing an identity

| Need | Expression |
| --- | --- |
| Current participant | `GetPlayerByIndex(i)`, `GetPlayerByID(id)`, `GetPlayers()` |
| Round history or a legacy integer parameter | `player.ID` |
| Owner, controller or last attacker | `obj->GetOwner()`, `obj->GetController()`, `obj->GetKiller()` |
| Stored integer even after a participant leaves | `obj->GetOwnerID()`, `obj->GetControllerID()`, `obj->GetKillerID()` |
| Team | `player->GetTeam()`, `GetTeamByIndex(i)`, `GetTeamByID(id)` |
| Shared state | `team.Data` or `player.Data` |

Player IDs start at one, may have gaps and are unique within a round. Indices start at zero and can change. A player reference becomes nil on removal. Save the ID, name and score separately for a historical scoreboard. Use `GetPlayerIDByIndex`, `GetPlayerIDs`, `GetTeamIDByIndex` or `player->GetTeamID()` when calling code that still requires integers. Team ID -1 means choosing a team, and 0 means no team. Both yield nil from `GetTeam()`.

```c
protected func InitializePlayer(proplist player, int x, int y, object base, proplist team)
{
    player->SetZoomByViewRange(500);
    player->GiveKnowledge([Hammer, Axe]);
    player->SetWealth(25);
    if (team) team.Data.JoinCount = (team.Data.JoinCount ?? 0) + 1;
    var crew = player->GetCrew(0);
    if (crew) crew->CreateContents(Shovel);
}
```

Initialization, removal, control, mouse, recruitment, ownership, relaunch, hostility, wealth, damage (including effects), energy change, death, value calculation and team-switch callbacks now receive references for the relevant player and team arguments. Forward those references through inherited calls. Check for nil when a player or team is optional. Object creation accepts a player or ID. Omitting the owner or passing nil inherits the creator's controller. Explicit `NO_OWNER` creates an unowned object. Calling `SetOwner(nil)` clears ownership.

## Scenario startup

A constant proplist supplies the same equipment to everyone. A four-element array supplies different configurations by team start slot or `(player.ID - 1) % 4`. A nil slot uses the defaults. Specify `Crew = []` for no crew. The default is one Clonk. Placement still uses the engine's crew profiles and construction-site search.

```c
static const PlayerStarts = {
    Crew = [[Clonk, 2]],
    Buildings = [[Flagpole, 1]],
    Knowledge = [Hammer, Axe],
    BaseMaterial = [[Bread, 5]],
    BaseProduction = [[Bread, 2]]
};

protected func InitializeScenarioEnvironment()
{
    for (var i = 0; i < 10; ++i) PlaceInEarth(Loam);
}
```

`Position` takes map coordinates. `EnforcePosition` bypasses the normal ground search. `Vehicles` and `Material` take definition/count pairs. The environment callback runs before rules and goals, with the same NoInitialize guard as the previous placement stage.

Players support `GiveKnowledge`, `HasKnowledge`, `GetKnowledge(index, category)` and `RemoveKnowledge`. The vendor library supplies material and production methods. Settlement libraries can register presets such as `GiveBasicKnowledge` with `AddProperties(Player, ...)` during definition initialization. Preserve scenario-specific lists when converting those helpers.

## Verification and origin

Run `python3 tools/test_player_migration.py`, `python3 tools/ci_scenarios.py build PlayerAPI.ocs` and `python3 tools/ci_savegame.py build`. Check multiplayer joins, departures and replays with the network and replay suites.

Based on [Marky's DynBoxClonk branch](https://github.com/DynBoxClonk/openclonk/tree/0ab105038), including the [player ID migration](https://github.com/DynBoxClonk/openclonk/commit/2a1c240984b47fac3c659ad2431e377aff42b853), [callbacks](https://github.com/DynBoxClonk/openclonk/commit/c473110d9e07587411a980c0b55e3765b7570e53), [player knowledge](https://github.com/DynBoxClonk/openclonk/commit/32d99d264eda13330fb99368bd6924eca71d23e1) and [team callbacks](https://github.com/DynBoxClonk/openclonk/commit/79fea8dcb0cd7cf334e06f32dc1ef65733782785). The bundled object and scenario layout is retained.
