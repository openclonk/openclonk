/**
	Flag refresh
	Builds many layouts of flags for four players and changes hostilities, teams,
	owners and flags. After every hostility or team change, the links, markers,
	ownership and power networks must match a plain recalculation for each flag.
	All states must also match the ones recorded when every flag still redrew all
	markers and replaced its power network after each change.
*/

static const TEST_Rounds = 25;

static test_players, test_owners, test_flags, test_structures, test_owner_changes;
static test_random, test_round, test_hash, test_checks, test_hashes;

protected func Initialize()
{
	SetGravity(0);
	test_players = [];
	test_owners = [];
	for (var i = 0; i < 4; ++i)
		CreateScriptPlayer(Format("Buddy%d", i), RGB(60 * i, 0, 255), nil, CSPF_NoEliminationCheck);
}

protected func InitializePlayer(int plr)
{
	// The test only uses script players, so it runs the same with or without others.
	if (GetPlayer(plr).Type != C4PT_Script)
		return EliminatePlayer(plr);
	GetPlayer(plr)->GetCrew(0)->RemoveObject();
	PushBack(test_players, plr);
	PushBack(test_owners, plr);
	if (GetLength(test_players) != 4)
		return;
	// The teams have been chosen at random.
	for (var player in test_players)
		GetPlayer(player)->SetTeam(1);
	test_random = 4711;
	test_hashes = [];
	ScheduleCall(nil, Scenario.NextRound, 5);
}

// The recorded states must not depend on the seed of the game.
func Rnd(int range)
{
	test_random = (test_random * 1103 + 12345) % 65521;
	return test_random % range;
}

func RndPlayer() { return test_players[Rnd(GetLength(test_players))]; }


/*-- Layouts --*/

func AddFlag(int x, int y, int radius, int owner)
{
	var def = [Flagpole, WindGenerator, Compensator, SteamEngine][Rnd(4)];
	var flag = CreateObject(def, x, y, owner);
	flag->SetPosition(x, y);
	if (radius != nil)
		flag->SetFlagRadius(radius);
	PushBack(test_flags, flag);
	if (def == Flagpole)
	{
		if (!Rnd(6)) flag->SetNeutral(true);
	}
	else if (Rnd(2) && def != Compensator)
		flag->RegisterPowerProduction(10 + 10 * Rnd(10));
	// Flags in another category do not receive the callbacks.
	if (!Rnd(12) && def != Flagpole)
		flag->SetCategory(C4D_StaticBack);
	return flag;
}

func AddStructure(int x, int y)
{
	var structure = CreateObject([ToolsWorkshop, Sawmill][Rnd(2)], x, y, RndPlayer());
	structure->SetPosition(x, y);
	PushBack(test_structures, structure);
	if (Rnd(3))
		structure->RegisterPowerRequest(10 + 10 * Rnd(8));
	return structure;
}

func AddRandomFlag()
{
	var owner = RndPlayer();
	if (!Rnd(8)) owner = NO_OWNER;
	return AddFlag(Rnd(LandscapeWidth()), Rnd(LandscapeHeight()), [nil, 0, 40, 90, 150, 200, 333][Rnd(7)], owner);
}

func BuildLayout()
{
	test_flags = [];
	test_structures = [];
	test_owner_changes = [];
	var kind = test_round % 5, count = 5 + Rnd(6);
	for (var i = 0; i < count; ++i)
	{
		// Anywhere
		if (kind == 0)
			AddRandomFlag();
		// A chain in which every link counts
		else if (kind == 1)
			AddFlag(60 + 100 * i, 400, 50 + Rnd(2), test_players[i / 3 % 4]);
		// A narrow cluster
		else if (kind == 2)
			AddFlag(700 + Rnd(300), 300 + Rnd(200), 90 + Rnd(60), RndPlayer());
		// Along the borders of the landscape
		else if (kind == 3)
			AddFlag([0, LandscapeWidth() - 1, Rnd(LandscapeWidth())][Rnd(3)], [0, LandscapeHeight() - 1][Rnd(2)], 100 + Rnd(100), RndPlayer());
		// Grid with radii which touch exactly
		else
			AddFlag(100 + 200 * (i % 4), 100 + 200 * (i / 4), 100, test_players[Rnd(2) * 2]);
	}
	for (var i = 0; i < 7; ++i)
	{
		var flag = test_flags[Rnd(count)];
		if (kind == 0 || !Rnd(4))
			AddStructure(Rnd(LandscapeWidth()), Rnd(LandscapeHeight()));
		else
			AddStructure(BoundBy(flag->GetX() + Rnd(200) - 100, 5, LandscapeWidth() - 5), BoundBy(flag->GetY() + Rnd(200) - 100, 5, LandscapeHeight() - 5));
	}
}

func ClearLayout()
{
	for (var obj in Concatenate(test_structures, test_flags))
		if (obj)
			obj->RemoveObject();
	if (GetLength(LIB_FLAG_FlagList))
		FatalError("Removed flags are still listed");
}


/*-- Rounds --*/

func NextRound()
{
	if (test_round >= TEST_Rounds)
		return Finish();
	test_hash = 0;
	BuildLayout();
	Record();
	ChangeAlliances();
	ScheduleCall(nil, Scenario.ChangeFlags, 3);
}

// Changes hostilities and teams. The callbacks below check the result of each step.
func ChangeAlliances()
{
	for (var i = 0; i < 4; ++i)
	{
		var player1 = RndPlayer(), player2 = RndPlayer();
		if (player1 == player2)
			continue;
		if (!Rnd(4))
			GetPlayer(player1)->SetTeam(1 + Rnd(3));
		else
		{
			// Often in one direction only, which makes both hostile.
			var hostile = !!Rnd(2);
			SetHostility(player1, player2, hostile, true);
			if (Rnd(2))
				SetHostility(player2, player1, hostile, true);
		}
		// There and back again within the same frame.
		if (!Rnd(4))
		{
			var old = Hostile(player1, player2, true);
			SetHostility(player1, player2, !old, true);
			SetHostility(player1, player2, old, true);
			SetHostility(player1, player2, old, true);
		}
	}
}

// These are called after the callbacks of all flags. Changes without an effect are not reported.
func OnHostilityChange() { if (test_flags) Check(); }
func OnTeamSwitch() { if (test_flags) Check(); }

func ChangeFlags()
{
	Record();
	// Everything at the same moment, with alliance changes in between.
	for (var i = 0; i < 3; ++i)
	{
		var index = Rnd(GetLength(test_flags));
		var flag = test_flags[index];
		var action = Rnd(6);
		if (!flag || action == 0)
			AddRandomFlag();
		else if (action == 1)
			flag->RemoveObject();
		else if (action == 2)
			flag->SetPosition(Rnd(LandscapeWidth()), Rnd(LandscapeHeight()));
		else if (action == 3)
			flag->SetOwner(RndPlayer());
		else if (action == 4)
			flag->SetFlagRadius(50 + Rnd(150));
		else
		{
			// A construction site
			var site = CreateObject(WindGenerator, Rnd(LandscapeWidth()), Rnd(LandscapeHeight()), RndPlayer());
			site->SetCon(50);
			PushBack(test_flags, site);
		}
		Record();
		if (Rnd(2))
			ChangeAlliances();
	}
	// Moving flags are taken out until they stop.
	ScheduleCall(nil, Scenario.ChangeWhileMoving, 13);
	ScheduleCall(nil, Scenario.FinishRound, 40);
}

func ChangeWhileMoving()
{
	Record();
	ChangeAlliances();
}

func FinishRound()
{
	Record();
	// Structures with a wrong owner and flags of the same age are corrected by the next change.
	for (var structure in test_structures)
		if (!Rnd(3))
			structure->SetOwner(RndPlayer());
	if (test_round % 5 == 2)
		for (var flag in test_flags)
			if (flag)
				flag.lib_flag.construction_time = 1;
	ChangeAlliances();
	// Eliminate players at the very end. The first one has an ally who inherits the flags.
	var remaining = TEST_Rounds - test_round;
	if (remaining <= 2)
	{
		var plr = test_players[remaining];
		if (remaining == 2)
		{
			SetHostility(plr, test_players[0], false, true);
			SetHostility(test_players[0], plr, false, true);
		}
		RemoveArrayValue(test_players, plr);
		EliminatePlayer(plr);
		return ScheduleCall(nil, Scenario.FinishElimination, 60);
	}
	EndRound();
}

func FinishElimination()
{
	Record();
	ChangeAlliances();
	EndRound();
}

func EndRound()
{
	PushBack(test_hashes, test_hash);
	ClearLayout();
	++test_round;
	ScheduleCall(nil, Scenario.NextRound, 3);
}

func Finish()
{
	Log("States of all rounds: %v", test_hashes);
	var recorded = GetRecordedHashes();
	for (var i = 0; i < TEST_Rounds; ++i)
		if (test_hashes[i] != recorded[i])
			FatalError(Format("The states in round %d differ from the recorded ones", i));
	Log("Flag refresh passed (%d checks)", test_checks);
}


/*-- Recorded states --*/

func Hash(int value) { test_hash = (test_hash * 1009 + value + 5000) % 2000003; }

// Player numbers depend on who has joined.
func HashOwner(int plr) { Hash(GetIndexOf(test_owners, plr)); }

func GetNumber(object obj)
{
	if (!obj) return -1;
	var index = GetIndexOf(test_flags, obj);
	if (index != -1) return index;
	index = GetIndexOf(test_structures, obj);
	if (index != -1) return GetLength(test_flags) + index;
	return -1;
}

// Adds the complete state of all flags and structures to the hash of this round.
func Record()
{
	for (var flag in test_flags)
	{
		if (!flag) continue;
		Hash(GetNumber(flag));
		HashOwner(flag->GetOwner());
		Hash(flag->GetFlagConstructionTime());
		for (var other in flag->GetLinkedFlags())
			Hash(GetNumber(other));
		for (var marker in GetMarkers(flag))
			Hash(marker);
	}
	for (var structure in test_structures)
		HashOwner(structure->GetOwner());
	// The order of the ownership callbacks. A structure can pass through several owners while flags
	// of the same age are sorted out, only the last one matters.
	var seen = [];
	for (var i = GetLength(test_owner_changes) - 2; i >= 0; i -= 2)
	{
		if (GetIndexOf(seen, test_owner_changes[i]) != -1) continue;
		PushBack(seen, test_owner_changes[i]);
		Hash(test_owner_changes[i]);
		Hash(test_owner_changes[i + 1]);
	}
	test_owner_changes = [];
	// Objects without power links are not part of any network.
	for (var network in GetNetworks())
		Hash(network);
	for (var i = 0; i < 20; ++i)
		HashOwner(GetOwnerOfPosition(Rnd(LandscapeWidth()), Rnd(LandscapeHeight())));
}

// Markers beyond the landscape are lost.
func IsInLandscape(int x, int y) { return Inside(x, 0, LandscapeWidth() - 1) && Inside(y, 0, LandscapeHeight() - 1); }

// Returns the target angle and position of every visible marker of the flag.
func GetMarkers(object flag)
{
	var markers = [], step = flag->GetFlagMarkerAngleStep(), index = 0;
	for (var marker in flag.lib_flag.range_markers)
	{
		var angle = index++ * step;
		// Faded out markers stay at the center of the flag.
		if (!marker || GetEffect("FadeOut", marker) || (!marker.fade && !GetEffect("FadeIn", marker)))
			continue;
		if (marker->GetOwner() != flag->GetOwner())
			FatalError("Wrong owner of flag marker");
		var target = GetEffect("MoveTo", marker) ?? { x = marker->GetX(), y = marker->GetY() };
		if (IsInLandscape(target.x, target.y))
			for (var value in [angle, target.x, target.y])
				PushBack(markers, value);
	}
	return markers;
}

// Returns for each flag and structure the first one with a power link in the same network.
func GetNetworks()
{
	var result = [];
	for (var i = GetLength(test_flags) + GetLength(test_structures) - 1; i >= 0; --i)
		result[i] = -1;
	for (var network in LIB_POWR_Networks)
	{
		if (!network) continue;
		var numbers = [];
		for (var link in network->GetAllPowerLinks())
			PushBack(numbers, GetNumber(link.obj));
		SortArray(numbers);
		for (var number in numbers)
		{
			if (number == -1) continue;
			// Links can be in two networks after a move, but not after an alliance change.
			if (result[number] == -1)
				result[number] = numbers[0];
			else
				result[number] += 100 + numbers[0];
		}
	}
	return result;
}


/*-- Comparison with a plain recalculation --*/

func IsConnected(object flag1, object flag2)
{
	return ObjectDistance(flag1, flag2) <= flag1->GetFlagRadius() + flag2->GetFlagRadius();
}

func Covers(object flag, int x, int y)
{
	return Distance(flag->GetX(), flag->GetY(), x, y) <= flag->GetFlagRadius();
}

func GetPlainFlagAt(int x, int y)
{
	var oldest;
	for (var flag in LIB_FLAG_FlagList)
		if (Covers(flag, x, y))
			if (!oldest || flag->GetFlagConstructionTime() < oldest->GetFlagConstructionTime())
				oldest = flag;
	return oldest;
}

func GetPlainOwnerAt(int x, int y)
{
	var flag = GetPlainFlagAt(x, y);
	if (flag) return flag->GetOwner();
	return NO_OWNER;
}

func Check()
{
	++test_checks;
	Record();
	// Every flag refreshes its links in the order of the callbacks and also sets them for the linked flags.
	var links = [], networks = [], refreshed = [];
	var callback_flags = FindObjects(Find_Func("IsFlagpole"), Find_Category(C4D_Environment));
	for (var flag in callback_flags)
	{
		var linked = [flag];
		for (var i = 0; i < GetLength(linked); ++i)
			for (var other in LIB_FLAG_FlagList)
				if (GetIndexOf(linked, other) == -1 && IsAllied(other->GetOwner(), flag->GetOwner()) && IsConnected(linked[i], other))
					PushBack(linked, other);
		for (var other in linked)
		{
			links[GetNumber(other)] = linked;
			networks[GetNumber(other)] = flag;
		}
	}
	// Links
	for (var flag in test_flags)
	{
		if (!flag) continue;
		var linked = links[GetNumber(flag)];
		// No callback, not found by any other flag
		if (!linked) continue;
		var actual = flag->GetLinkedFlags();
		if (GetLength(actual) != GetLength(linked) - 1 || GetIndexOf(actual, flag) != -1)
			FatalError(Format("Round %d: wrong number of links for %v", test_round, flag));
		for (var other in actual)
			if (GetIndexOf(linked, other) == -1)
				FatalError(Format("Round %d: wrong link between %v and %v", test_round, flag, other));
	}
	// Markers
	for (var flag in LIB_FLAG_FlagList)
		CheckMarkers(flag);
	// Ownership
	for (var i = 0; i < 20; ++i)
	{
		var x = Rnd(LandscapeWidth()), y = Rnd(LandscapeHeight());
		if (GetOwnerOfPosition(x, y) != GetPlainOwnerAt(x, y))
			FatalError("Wrong owner of position");
	}
	for (var structure in test_structures)
		for (var flag in callback_flags)
			if ((flag->GetX() - structure->GetX())**2 + (flag->GetY() - structure->GetY())**2 <= flag->GetFlagRadius()**2)
			{
				if (structure->GetOwner() != GetPlainOwnerAt(structure->GetX(), structure->GetY()))
					FatalError(Format("Round %d: wrong owner of %v", test_round, structure));
				break;
			}
	// Two power links are in the same network exactly if their flags were linked by the same flag.
	var actual = GetNetworks(), groups = [], indices = [];
	var objects = Concatenate(test_flags, test_structures);
	for (var i = 0; i < GetLength(objects); ++i)
	{
		if (actual[i] == -1) continue;
		var at = GetPlainFlagAt(objects[i]->GetX(), objects[i]->GetY()), group = "neutral";
		if (at)
			group = networks[GetNumber(at)];
		// A flag without callbacks keeps its old network.
		if (!group) continue;
		var index = GetIndexOf(groups, group);
		if (index == -1)
		{
			if (GetIndexOf(indices, actual[i]) != -1)
				FatalError(Format("Round %d: separate power networks are joined at %v", test_round, objects[i]));
			PushBack(groups, group);
			PushBack(indices, actual[i]);
		}
		else if (indices[index] != actual[i])
			FatalError(Format("Round %d: power network is split at %v", test_round, objects[i]));
	}
}

func CheckMarkers(object flag)
{
	var expected = [], radius = flag->GetFlagRadius();
	for (var angle = 0; radius && angle < 360; angle += flag->GetFlagMarkerAngleStep())
	{
		var x = flag->GetX() + Sin(angle, radius), y = flag->GetY() - Cos(angle, radius), visible = IsInLandscape(x, y);
		for (var other in LIB_FLAG_FlagList)
			if (other != flag && Covers(other, x, y))
				if (other->GetFlagConstructionTime() < flag->GetFlagConstructionTime() || IsAllied(other->GetOwner(), flag->GetOwner()))
					visible = false;
		if (visible)
			for (var value in [angle, x, y])
				PushBack(expected, value);
	}
	if (!DeepEqual(GetMarkers(flag), expected))
		FatalError(Format("Round %d: wrong markers for %v", test_round, flag));
}

// Copied from the log of a run in which every flag did the full work.
func GetRecordedHashes()
{
	return [52431, 1367660, 351608, 452539, 927293, 1570017, 327094, 1045370, 270824, 72792, 1885027, 278510, 1911197, 1491586, 273021, 1709771, 1209721, 1900967, 1346049, 1933450, 1281905, 716973, 1336240, 503455, 205790];
}
