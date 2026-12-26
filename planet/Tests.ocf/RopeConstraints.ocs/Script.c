// The engine constraints must move rope particles exactly like the script calculation, and
// a resting bridge or ladder must react to its surroundings at once.

static bridge, ladder, rest_position;

func Initialize()
{
	ClearFreeRect(0, 0, LandscapeWidth(), LandscapeHeight());
	DrawMaterialQuad("Granite", 0, 200, 140, 200, 140, 320, 0, 320);
	DrawMaterialQuad("Granite", 240, 200, 480, 200, 480, 320, 240, 320);
	DrawMaterialQuad("Granite", 300, 40, 400, 40, 400, 50, 300, 50);
	TestLandscapeConstraint();

	Ropebridge->Create(136, 199, 244, 199);
	bridge = FindObject(Find_ID(Ropebridge));
	ladder = CreateObject(Ropeladder, 350, 55);
	ladder->Unroll(1, COMD_Up);
	AddEffect("CheckSegments", nil, 1, 1);
	ScheduleCall(nil, Scenario.CheckRest, 600);
}

// Script version of ConstrainRopeLandscape.
func Reference(array particles)
{
	for (var part in particles)
	{
		var x = (part.x + 50) / 100, y = (part.y + 50) / 100;
		if (!GBackSolid(x, y)) continue;
		var xdir = -1, ydir = -1, found = false;
		if (part.x < part.oldx) xdir = 1;
		if (part.y < part.oldy) ydir = 1;
		for (var pos in LIB_ROPE_LandscapeMoveDirs)
			if (!GBackSolid(x + xdir * pos[0], y + ydir * pos[1]))
			{
				if (pos[0]) part.x = (x + xdir * pos[0]) * 100 - xdir * 50 + xdir;
				if (pos[1]) part.y = (y + ydir * pos[1]) * 100 - ydir * 50 + ydir;
				part.friction = 1;
				found = true;
				break;
			}
		if (!found)
		{
			part.x = part.oldx;
			part.y = part.oldy;
		}
	}
}

func TestLandscapeConstraint()
{
	var native = [], script = [], solid = 0;
	for (var i = 0; i < 2000; i++)
	{
		var x = (Random(500) - 10) * 100 + Random(100), y = (Random(340) - 10) * 100 + Random(100);
		var oldx = x + Random(1000) - 500, oldy = y + Random(1000) - 500;
		native[i] = {x = x, y = y, oldx = oldx, oldy = oldy, friction = 0};
		script[i] = {x = x, y = y, oldx = oldx, oldy = oldy, friction = 0};
	}
	ConstrainRopeLandscape(native, 100, LIB_ROPE_LandscapeMoveDirs);
	Reference(script);
	if (!DeepEqual(native, script)) FatalError("Landscape constraint differs from the script calculation");
	for (var part in native) solid += part.friction;
	if (solid < 20) FatalError("Too few particles were moved out of the ground");
}

// Segments may only skip updates if they are where their particles are.
global func FxCheckSegmentsTimer()
{
	for (var rope in [bridge, ladder])
		if (rope)
			for (var i = 1; i < rope.lib_rope_particle_count; i++)
			{
				var part = rope.lib_rope_particles[i], segment = rope.lib_rope_segments[i];
				// Ladder segments are at full pixels.
				var limit = 51 + LIB_ROPE_DrawTolerance;
				if (Abs(segment->GetX(100) - part.x) > limit || Abs(segment->GetY(100) - part.y) > limit)
					FatalError(Format("Segment %d of %v is not at its particle", i, rope));
			}
}

func CheckRest()
{
	rest_position = bridge.lib_rope_particles[11].y;
	// A vehicle dropped onto the bridge must pull it down.
	CreateObjectAbove(Lorry, 190, rest_position / 100 - 15);
	ScheduleCall(nil, Scenario.CheckLoad, 60);
	// Ground appearing at the end of the ladder must push it away in the next step.
	var last = ladder.lib_rope_particles[-1];
	var x = last.x / 100, y = last.y / 100;
	DrawMaterialQuad("Earth", x - 3, y - 3, x + 3, y - 3, x + 3, y + 3, x - 3, y + 3);
	ladder->TimeStep();
	last = ladder.lib_rope_particles[-1];
	if (GBackSolid((last.x + 50) / 100, (last.y + 50) / 100)) FatalError("Resting ladder ignores new ground");
}

func CheckLoad()
{
	if (bridge.lib_rope_particles[11].y <= rest_position + 50) FatalError("Resting bridge ignores a load");
	Log("Rope checks passed");
}
