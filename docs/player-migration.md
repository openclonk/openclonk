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
| Current participant | `GetPlayerByIndex(i)`, `GetPlayer(id)`, `GetPlayers()` |
| Round history or a legacy integer parameter | `player.ID` |
| Owner, controller or last attacker | `obj->GetOwner()`, `obj->GetController()`, `obj->GetKiller()` |
| Stored integer even after a participant leaves | `obj->GetOwnerID()`, `obj->GetControllerID()`, `obj->GetKillerID()` |
| Team | `player->GetTeam()`, `GetTeamByIndex(i)`, `GetTeamByID(id)` |
| Shared state | `team.Data` or `player.Data` |

Player IDs start at one, may have gaps and are unique within a round. Indices start at zero and can change. A player reference becomes nil on removal. Save the ID, name and score separately for a historical scoreboard. Use `GetPlayerIDByIndex`, `GetPlayerIDs`, `GetTeamIDByIndex` or `player->GetTeamID()` when calling code that still requires integers. Team ID -1 means choosing a team, and 0 means no team. Both yield nil from `GetTeam()`.

```c
protected func InitializePlayer(proplist player, int x, int y, proplist team)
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

## Removed globals and callback arguments

The fourth argument of `InitializePlayer` is now the team. The optional fifth argument is the script player definition. Scripts that used the old base object must select their building explicitly. The converter stops for an ambiguous fourth argument or a use beyond simple forwarding.

Use `--finish` for scripts already using ID-based accessors. It converts simple global calls. Review optional players, computed or nested arguments, side effects, the old zoom limits object, broadcasts to all players and scheduled scoreboard strings by hand. A player reference may become nil after a departure. Check it before calling a method. An omitted, nil, zero or invalid argument to `GetPlayer` returns nil. Use `GetPlayerByIndex(0)` to select the first joined player.

| Old call | Current expression |
| --- | --- |
| `GetPlayerID(plr)` | `player.ID` or the ID already held in `plr` |
| `GetPlayerByID(id)` | `GetPlayer(id)` |
| `GetPlayerName(plr)`, `GetTaggedPlayerName(plr)` | `player->GetName()`, `player->GetTaggedName()` |
| `GetCrew(plr, i)` | `player->GetCrew(i)` |
| `SetWealth(plr, value)`, `DoWealth(plr, change)` | `player->SetWealth(value)`, `player->DoWealth(change)` |
| `GetPlayerZoomLimits(plr).MaxWidth` | `player.ZoomLimit_MaxWidth` |
| `GetTeamName(id)`, `GetTeamColor(id)` | `team.Name`, `team->GetColor()` |
| `DoScoreboardShow(1, plr + 1)` | `DoScoreboardShow(1, player)` |

Teams expose read-only `ID`, `Name` and `Color`. Store per-team scenario state in `team.Data`. The engine restores team references by ID when loading a save or changing sections.

Automatic elimination for empty crews stays enabled by default. Set `player.RequireCrew = false` before removing the last crew member to allow a spectator or a delayed respawn. Restore it after recruitment. The setting is saved with the player.

Player arguments to sound, landscape, league, message board, player data, evaluation, scoreboard, visibility and crew functions accept a reference or an ID. Keep IDs for historical results, numeric GUI fields and arrays. `DoScoreboardShow` accepts an unshifted ID. Omit the target for all players.

## Missing players and compatibility

The old `GetPlayerID(plr)` returned zero for an absent player. A raw `NO_OWNER` is -1, which indexes the last element of a C4Script array. Skip updates without a player or reserve slot zero for anonymous actions. The converter preserves the zero fallback for simple lookups and requests review for complex arguments.

`MessageWindow(msg, player, icon, caption)`, `IsAllied(a, b)` and `FindBase(player, index)` accept player references or round IDs. Missing players have no base or allies. A nil message recipient broadcasts to everyone. Check the recipient before sending private messages. `GetPlayerInTeamCount(team)` accepts a team reference or ID. Numeric -1 counts players choosing a team, and zero counts unassigned players.

For a temporary scoreboard, check that the recipient is present before showing it. Schedule the hide using the same unshifted ID. An unowned vendor offers no purchases. A sale without an account leaves the item and its contents intact.

## Scenario startup

A constant proplist supplies the same equipment to everyone. A four-element array supplies different configurations by team start slot or `(player.ID - 1) % 4`. A nil slot uses the defaults. Specify `Crew = []` for no crew. The default is one Clonk. Override `player->PlaceStartingEquipment(start, x, y, default_crew)` to customize placement. Return the final [x, y] for InitializePlayer. The engine still supplies crew profiles and terrain searches.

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
