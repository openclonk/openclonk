/**
	Profile Slice

	A fixed, frame-driven workload that exercises a vertical slice of the
	engine (object physics, crew pathfinding, vegetation, animals, liquids,
	fire and explosions that change the landscape). Meant to be run with the
	headless server, either plain as a smoke test or under a profiler, see
	tools/profile_slice.sh.

	Phases are defined in frames, so every run does the same amount of
	simulation work. The wall clock time of each phase is logged together
	with some state counters, and the game ends by itself afterwards.

	Log lines intended for tools start with "ProfileSlice:".
*/

static const PS_BasePhaseFrames = 360;
static const PS_NumCrew = 16;
// Frames per second of the last phase while a runtime join is awaited
// (--scenpar=WaitForJoin=1, see tools/ci_network.py).
static const PS_WaitForJoinSpeed = 15;

static ps_player;
static ps_phase_frames;
static ps_phase;
static ps_phase_frame;
static ps_phase_start_time;
static ps_total_start_time;
static ps_results;
static ps_runtime_join;

// Phase table: name and per-frame workload function.
static const PS_Phases = [
	["world",      "PS_PhaseWorld"],
	["objects",    "PS_PhaseObjects"],
	["liquids",    "PS_PhaseLiquids"],
	["explosions", "PS_PhaseExplosions"],
	["settle",     "PS_PhaseSettle"]
];

func Initialize()
{
	// Run as fast as the engine allows (SetGameSpeed caps at 1000 fps).
	// --scenpar=Speed=N slows the run down, see tools/ci_network.py.
	SetGameSpeed(SCENPAR_Speed);
	// Environment.
	Tree_Coniferous->Place(25);
	Tree_Deciduous->Place(15);
	Grass->Place(85);
	Flower->Place(20);
	Wipf->Place(8);
	Fish->Place(12);
	// The crew belongs to a script player so the run does not depend on
	// local player files.
	CreateScriptPlayer("ProfileBot", RGB(0, 120, 255), nil, CSPF_NoEliminationCheck);
	return true;
}

func InitializePlayer(int player)
{
	if (GetPlayerType(player) != C4PT_Script)
	{
		// A player of a client that joined the running game: stop waiting.
		if (FrameCounter() > 0 && !ps_runtime_join)
		{
			Log("ProfileSlice: runtime join at frame %d", FrameCounter());
			ps_runtime_join = true;
			SetGameSpeed(SCENPAR_Speed);
		}
		// Human players (e.g. auto-joined local profiles) only watch.
		for (var i = GetCrewCount(player) - 1; i >= 0; i--)
			GetCrew(player, i)->RemoveObject();
		return;
	}
	if (ps_player != nil) return;
	ps_player = player;
	for (var i = 0; i < PS_NumCrew; i++)
	{
		var x = 80 + i * (LandscapeWidth() - 160) / PS_NumCrew;
		var clonk = CreateObject(Clonk, x, PS_SurfaceY(x) - 10, player);
		clonk->MakeCrewMember(player);
		// Keep the crew alive so pathfinding stays part of every phase.
		clonk->MakeInvincible(true);
	}
	PS_Start();
}

func PS_Start()
{
	StartScriptProfiler();
	ps_results = [];
	ps_phase = 0;
	ps_phase_frame = 0;
	// --scenpar=Length=N scales the run for profiling.
	ps_phase_frames = PS_BasePhaseFrames * Max(SCENPAR_Length, 1);
	ps_total_start_time = GetTime();
	ps_phase_start_time = ps_total_start_time;
	Log("ProfileSlice: start frame=%d", FrameCounter());
	AddEffect("ProfileSliceDriver", nil, 1, 1);
}

global func FxProfileSliceDriverTimer()
{
	return Scenario->PS_Tick();
}

func PS_Tick()
{
	var phase = PS_Phases[ps_phase];
	Call(phase[1], ps_phase_frame);
	PS_CommandCrew();
	if (++ps_phase_frame < ps_phase_frames)
		return FX_OK;
	// Phase done: record timing.
	var now = GetTime();
	var ms = now - ps_phase_start_time;
	var objects = ObjectCount(Find_Not(Find_Category(C4D_Rule | C4D_Goal | C4D_Environment)));
	Log("ProfileSlice: phase=%s frames=%d ms=%d us_per_frame=%d objects=%d crew=%d", phase[0], ps_phase_frames, ms, ms * 1000 / ps_phase_frames, objects, GetCrewCount(ps_player));
	PushBack(ps_results, [phase[0], ms]);
	ps_phase_start_time = now;
	ps_phase_frame = 0;
	if (++ps_phase < GetLength(PS_Phases))
	{
		// A network test expects a client to join the running game, and
		// the other clients quit at a fixed frame. Give a slow joiner time:
		// the last phase runs slowly until it has joined. That changes
		// only the wall clock time, not what happens in the game.
		if (SCENPAR_WaitForJoin && !ps_runtime_join && ps_phase == GetLength(PS_Phases) - 1)
		{
			Log("ProfileSlice: waiting for the runtime join");
			SetGameSpeed(PS_WaitForJoinSpeed);
		}
		return FX_OK;
	}
	PS_Finish();
	return FX_Execute_Kill;
}

func PS_Finish()
{
	var total = GetTime() - ps_total_start_time;
	Log("ProfileSlice: total frames=%d ms=%d", ps_phase_frames * GetLength(PS_Phases), total);
	// State summary, useful to eyeball that the slice did what it should.
	Log("ProfileSlice: state rocks=%d coconuts=%d trees=%d burning=%d animals=%d water=%d lava=%d", ObjectCount(Find_ID(Rock)), ObjectCount(Find_ID(Coconut)), ObjectCount(Find_Func("IsTree")), ObjectCount(Find_OCF(OCF_OnFire)), ObjectCount(Find_Or(Find_ID(Wipf), Find_ID(Fish))), GetMaterialCount(Material("Water")), GetMaterialCount(Material("Lava")));
	// Fingerprint of the simulation state: identical for identical runs
	// (same --seed and engine), so it doubles as a determinism check.
	Log("ProfileSlice: checksum=%d", PS_Checksum());
	StopScriptProfiler();
	Log("ProfileSlice: done");
	GameOver();
}

/* --- Phases --- */

// Phase 0: just the world ticking (vegetation, animals, walking crew).
func PS_PhaseWorld(int frame) {}

// Phase 1: rain down loose objects that bounce, roll and collide.
func PS_PhaseObjects(int frame)
{
	if (frame % 2) return;
	var x = 40 + Random(LandscapeWidth() - 80);
	var obj = CreateObject([Rock, Coconut, Wood, Loam][Random(4)], x, 20);
	obj->SetXDir(Random(41) - 20);
}

// Phase 2: pour liquids, which flow and interact (lava + water).
func PS_PhaseLiquids(int frame)
{
	if (frame % 6) return;
	CastPXS("Water", 150, 20, 300 + Random(400), 30);
	if (frame % 24 == 0)
		CastPXS("Lava", 60, 15, 900 + Random(300), 30);
}

// Phase 3: explosions dig into the landscape and set things on fire.
func PS_PhaseExplosions(int frame)
{
	if (frame % 12) return;
	var x = 60 + Random(LandscapeWidth() - 120);
	var y = PS_SurfaceY(x) + Random(30);
	CreateObject(Firestone, x, y)->Explode(25 + Random(15));
	if (frame % 60 == 0)
	{
		var tree = FindObject(Find_Func("IsTree"), Find_Not(Find_OCF(OCF_OnFire)), Sort_Random());
		if (tree) tree->Incinerate();
	}
}

// Phase 4: no new work, let fire, liquids and objects settle.
func PS_PhaseSettle(int frame) {}

/* --- Helpers --- */

// Every 90 frames send each crew member to a new spot on the surface,
// which exercises the C4Command / pathfinding code.
func PS_CommandCrew()
{
	if (ps_phase_frame % 90) return;
	for (var i = 0; i < GetCrewCount(ps_player); i++)
	{
		var clonk = GetCrew(ps_player, i);
		var x = 40 + Random(LandscapeWidth() - 80);
		clonk->SetCommand("MoveTo", nil, x, PS_SurfaceY(x) - 10);
	}
}

func PS_Checksum()
{
	// Small modulus so sum * 31 stays within 32 bit script integers.
	var sum = 0;
	for (var obj in FindObjects(Find_Not(Find_Category(C4D_Rule | C4D_Goal | C4D_Environment))))
		sum = (sum * 31 + obj->GetX() * 1009 + obj->GetY() * 13 + obj->GetCon()) % 1000003;
	for (var mat in ["Water", "Lava", "Earth", "Rock", "Sand", "Ashes"])
		sum = (sum * 31 + GetMaterialCount(Material(mat))) % 1000003;
	return sum;
}

func PS_SurfaceY(int x)
{
	var y = 0;
	while (y < LandscapeHeight() && !GBackSemiSolid(x, y))
		y += 2;
	return y;
}
