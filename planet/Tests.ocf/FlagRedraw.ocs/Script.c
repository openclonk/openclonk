/**
	Flag redraw
	Plays the same random changes to flags twice: the first run redraws all flags after
	each change, the second one skips the flags which are not affected. Markers, links
	and owners of all flags must be the same after every step.
*/

static const TEST_Rounds = 7;
static const TEST_Steps = 24;
static const TEST_Seed = 4711;

static test_players, test_flags, test_structures, test_vehicles;
static test_run, test_round, test_step, test_start, test_random, test_states, test_checks, test_hash;

protected func Initialize()
{
	SetGravity(0);
	test_run = test_round = test_checks = test_hash = 0;
	test_states = [];
	test_random = TEST_Seed;
	JoinPlayers();
}

// Each run has its own players, because some are eliminated.
func JoinPlayers()
{
	test_players = [];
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
	if (GetLength(test_players) == 4)
		ScheduleCall(nil, Scenario.StartRound, 5);
}

func Rnd(int range)
{
	test_random = (test_random * 1103 + 12345) % 65521;
	return test_random % range;
}

func RndPlayer() { return test_players[Rnd(4)]; }
func RndX() { return 100 + Rnd(LandscapeWidth() - 200); }
func RndY() { return 100 + Rnd(LandscapeHeight() - 200); }


/*-- Rounds --*/

func StartRound()
{
	test_flags = [];
	test_structures = [];
	test_vehicles = [];
	test_step = 0;
	test_start = FrameCounter();
	// The teams have been chosen at random. The order within a team determines who inherits the flags.
	for (var team in [2, 1])
		for (var plr in test_players)
			if (GetPlayerName(plr))
				GetPlayer(plr)->SetTeam(team);
	for (var plr1 in test_players)
		for (var plr2 in test_players)
			if (plr1 != plr2 && GetPlayerName(plr1) && GetPlayerName(plr2))
				SetHostility(plr1, plr2, test_round % 2, true);
	for (var i = 4 + Rnd(12); i > 0; --i)
		AddFlag();
	for (var i = 0; i < 4; ++i)
	{
		var structure = CreateObject([ToolsWorkshop, Sawmill][Rnd(2)], RndX(), RndY(), RndPlayer());
		structure->SetPosition(structure->GetX(), structure->GetY());
		PushBack(test_structures, structure);
	}
	Record("start");
	Step();
}

func Step()
{
	// Moving flags are taken out and added again by their own timers.
	Record("wait");
	if (test_step++ >= TEST_Steps)
	{
		if (test_round == TEST_Rounds - 1)
			return ScheduleCall(nil, Scenario.FinishRun, 300);
		return FinishRound();
	}
	for (var i = Rnd(3); i >= 0; --i)
		Record(Change());
	ScheduleCall(nil, Scenario.Step, [1, 2, 5, 13, 26][Rnd(5)]);
}

func FinishRound()
{
	for (var obj in Concatenate(Concatenate(test_flags, test_vehicles), test_structures))
		if (obj)
			obj->RemoveObject();
	for (var marker in FindObjects(Find_ID(Library_Flag_Marker)))
		marker->RemoveObject();
	++test_round;
	ScheduleCall(nil, Scenario.StartRound, 2);
}

func FinishRun()
{
	// All markers have arrived.
	for (var marker in FindObjects(Find_ID(Library_Flag_Marker)))
		if (GetEffect("MoveTo", marker) || GetEffect("FadeOut", marker))
			FatalError("Flag marker does not stop");
	Record("end");
	Log("Run %d: %d states, hash %d", test_run, test_checks, test_hash);
	FinishRound();
	ClearScheduleCall(nil, Scenario.StartRound);
	if (test_run++ == 1)
		return Log("Flag redraw passed (%d states)", test_checks);
	for (var plr in test_players)
		if (GetPlayerName(plr))
			EliminatePlayer(plr);
	test_round = test_checks = test_hash = 0;
	test_random = TEST_Seed;
	// The new players get the same numbers once these have left.
	ScheduleCall(nil, Scenario.JoinPlayers, 100);
}


/*-- Changes --*/

func AddFlag()
{
	var x = RndX(), y = RndY();
	// Often close to another flag or at the very same spot
	var near = test_flags[Rnd(Max(1, GetLength(test_flags)))];
	if (near && Rnd(3))
	{
		var distance = [0, 60, 150][Rnd(3)];
		x = BoundBy(near->GetX() + Rnd(2 * distance + 1) - distance, 0, LandscapeWidth() - 1);
		y = BoundBy(near->GetY() + Rnd(2 * distance + 1) - distance, 0, LandscapeHeight() - 1);
	}
	var owner = RndPlayer();
	if (!Rnd(8)) owner = NO_OWNER;
	var def = [Flagpole, SteamEngine][Rnd(2)];
	var flag = CreateObject(def, x, y, owner);
	flag->SetPosition(x, y);
	PushBack(test_flags, flag);
	return "build";
}

func Change()
{
	var action = Rnd(17);
	var flag = test_flags[Rnd(GetLength(test_flags))];
	if (!flag || action <= 1)
		return AddFlag();
	if (action <= 3 || flag->GetID() == Library_BlockOwnershipArea)
	{
		flag->RemoveObject();
		return "destroy";
	}
	if (action == 4)
	{
		flag->SetPosition(RndX(), RndY());
		return "move";
	}
	if (action == 5)
	{
		// Onto another flag, without waiting for the timer
		var other = test_flags[Rnd(GetLength(test_flags))];
		if (other) flag->SetPosition(other->GetX(), other->GetY());
		flag->SetFlagRadius(40 + Rnd(200));
		return "move and resize";
	}
	if (action == 6)
	{
		flag->SetOwner(RndPlayer());
		return "change owner";
	}
	if (action == 7)
	{
		flag->SetFlagRadius([0, 40, 90, 150, 200, 333][Rnd(6)]);
		return "resize";
	}
	if (action == 8)
	{
		var plr1 = RndPlayer(), plr2 = RndPlayer();
		if (plr1 == plr2 || !GetPlayerName(plr1) || !GetPlayerName(plr2))
			return "no change";
		if (Rnd(2))
		{
			SetHostility(plr1, plr2, Rnd(2), true);
			return "change hostility";
		}
		// The flags get no callback, so the next redraw has to notice it.
		var hostile = !Hostile(plr1, plr2);
		SetFlagCategory(C4D_Structure);
		SetHostility(plr1, plr2, hostile, true);
		SetHostility(plr2, plr1, hostile, true);
		SetFlagCategory(C4D_Structure | C4D_Environment);
		AddFlag();
		return "change hostility without callback";
	}
	if (action == 9)
	{
		var plr = RndPlayer();
		if (GetPlayerName(plr))
			GetPlayer(plr)->SetTeam(1 + Rnd(3));
		return "change team";
	}
	if (action <= 11)
	{
		// Let a vehicle carry the flag or stop it
		if (flag->Contained())
		{
			flag->Exit();
			return "exit";
		}
		var vehicle = CreateObject(Lorry, flag->GetX(), flag->GetY(), NO_OWNER);
		vehicle->SetPosition(flag->GetX(), flag->GetY());
		PushBack(test_vehicles, vehicle);
		if (action == 10)
			flag->Enter(vehicle);
		else
			vehicle->CreateEffect(FxCarry, 1, 1, flag);
		vehicle->CreateEffect(FxDrive, 1, 1, Rnd(9) - 4, Rnd(5) - 2, 10 + Rnd(40));
		return "carry";
	}
	if (action == 12)
	{
		// Same age as another flag
		var other = test_flags[Rnd(GetLength(test_flags))];
		if (other && other.lib_flag) flag.lib_flag.construction_time = other->GetFlagConstructionTime() - Rnd(2);
		return "change age";
	}
	if (action == 13)
	{
		// The area is not a circle and comes without a redraw.
		Library_BlockOwnershipArea->BlockRectangle(Rectangle(RndX(), RndY(), 50 + Rnd(400), 20 + Rnd(200)));
		PushBack(test_flags, LIB_FLAG_FlagList[-1]);
		return "block area";
	}
	if (action == 14)
	{
		// Redraw a single flag at a place which it leaves again before the next redraw.
		var x = flag->GetX(), y = flag->GetY();
		flag->SetPosition(RndX(), RndY());
		flag->RedrawFlagRadius();
		flag->SetPosition(x, y);
		return Format("single redraw, %s", AddFlag());
	}
	if (action == 15)
	{
		RedrawAllFlagRadiuses();
		return "redraw all";
	}
	if (test_round >= TEST_Rounds - 2 && test_step > 10 && test_step < 14)
	{
		// An ally or nobody inherits the flags.
		var plr = test_players[test_round % 2];
		if (GetPlayerName(plr))
			EliminatePlayer(plr);
		return "eliminate";
	}
	if (flag->GetID() == Flagpole)
		flag->SetNeutral(!flag->IsNeutral());
	return "neutral";
}

func SetFlagCategory(int category)
{
	for (var flag in test_flags)
		if (flag && flag.lib_flag)
			flag->SetCategory(category);
}

static const FxDrive = new Effect
{
	Construction = func(int dx, int dy, int duration)
	{
		this.dx = dx;
		this.dy = dy;
		this.duration = duration;
	},
	Timer = func(int time)
	{
		Target->SetPosition(BoundBy(Target->GetX() + this.dx, 50, LandscapeWidth() - 50), BoundBy(Target->GetY() + this.dy, 50, LandscapeHeight() - 50));
		if (time >= this.duration)
			return FX_Execute_Kill;
	}
};

static const FxCarry = new Effect
{
	Construction = func(object flag) { this.flag = flag; },
	Timer = func()
	{
		if (!this.flag || !GetEffect("FxDrive", Target))
			return FX_Execute_Kill;
		this.flag->SetPosition(Target->GetX(), Target->GetY());
	}
};


/*-- States --*/

// Compares the state of all flags and structures with the one in the other run.
func Record(string change)
{
	var state = [];
	for (var i = 0; i < GetLength(test_flags); ++i)
		PushBack(state, GetFlagState(test_flags[i]));
	var owners = [];
	for (var structure in test_structures)
		PushBack(owners, GetIndexOf(test_players, structure->GetOwner()));
	PushBack(state, owners);
	for (var values in state)
		for (var value in values)
			test_hash = (test_hash * 1009 + value + 100000) % 2000003;
	if (test_run == 0)
		test_states[test_checks] = state;
	else
		for (var i = 0; i < GetLength(state); ++i)
			if (!DeepEqual(test_states[test_checks][i], state[i]))
			{
				Log("Flag %d of %d", i, GetLength(test_flags));
				Log("Expected: %v", test_states[test_checks][i]);
				Log("Found: %v", state[i]);
				FatalError(Format("Round %d, step %d: different state after \"%s\"", test_round, test_step, change));
			}
	++test_checks;
}

// Returns owner, position, age and links of a flag and the target of each visible marker.
func GetFlagState(object flag)
{
	if (!flag)
		return [];
	var state = [GetIndexOf(test_players, flag->GetOwner()), flag->GetX(), flag->GetY()];
	if (!flag.lib_flag)
		return state;
	PushBack(state, flag->GetFlagConstructionTime() - test_start);
	for (var other in flag->GetLinkedFlags())
		PushBack(state, GetIndexOf(test_flags, other));
	var index = 0;
	for (var marker in flag.lib_flag.range_markers)
	{
		++index;
		if (!marker || GetEffect("FadeOut", marker) || (!marker.fade && !GetEffect("FadeIn", marker)))
			continue;
		if (marker->GetOwner() != flag->GetOwner())
			FatalError("Wrong owner of flag marker");
		var target = GetEffect("MoveTo", marker) ?? { x = marker->GetX(), y = marker->GetY() };
		// Markers beyond the landscape are lost.
		if (!Inside(target.x, 0, LandscapeWidth() - 1) || !Inside(target.y, 0, LandscapeHeight() - 1))
			continue;
		PushBack(state, index);
		PushBack(state, target.x);
		PushBack(state, target.y);
	}
	return state;
}
