/* Run with either or both axes enabled. The small world also exercises
   viewports showing several copies of the same object. */

static runner, visits;

global func CountWrapVisit()
{
	++visits;
	return true;
}

global func CountNestedWrapVisit()
{
	++visits;
	return ObjectCount(Find_ID(Rock), Find_AtRect(-500, -500, 1000, 1000)) == 2;
}

func Check(bool condition, string test)
{
	if (!condition) FatalError(Format("WorldWrap failed at %s", test));
}

func Initialize()
{
	var w = LandscapeWidth(), h = LandscapeHeight();
	var wx = LandscapeWrapX(), wy = LandscapeWrapY();
	var px = 0, py = 0;
	if (wx) px = w;
	if (wy) py = h;
	ClearFreeRect(0, 0, w, h);
	Check(NormalizeX(-2 * w - 1) == -2 * w - 1 + 3 * px, "negative X");
	Check(NormalizeY(3 * h + 1) == 3 * h + 1 - 3 * py, "positive Y");
	Check(WorldDeltaX(w - 2, 1) == 3 - w + px, "delta X");
	Check(WorldDeltaY(1, h - 2) == h - 3 - py, "delta Y");
	Check(WorldDeltaX(0, w / 2) == w / 2, "half period");
	Check(Distance(0, 0, w, 0) == w, "vector length");

	Check(GetPathLength(10, 10, w - 10, 10) == Abs(w - 20 - px), "path length X");
	Check(GetPathLength(10, 10, 10, h - 10) == Abs(h - 20 - py), "path length Y");

	var a = CreateObject(Rock, 2, 2);
	var b = CreateObject(Rock, w - 1, h - 2);
	var expected = Distance(0, 0, w - 3 - px, h - 4 - py);
	Check(a->ObjectDistance(b) == expected, "object distance");
	Check(WorldDistance(2, 2, w - 1, h - 2) == expected, "world distance");
	// The opposite corner lies within this narrow cone only with both axes wrapped.
	var corner = Find_And(Find_ID(Rock), Find_Cone(5, Angle(0, 0, -3, -4), 1));
	Check((a->FindObject(Find_Exclude(a), corner) == b) == (wx && wy), "nested cone");
	// The synchronized rotation follows the nearest image on each enabled
	// axis, even though a projected viewport may draw a different angle.
	var pointer = CreateObject(GUI_GoalArrow, 2, 2);
	pointer->SetAction("Show", a);
	Check(pointer->SetVisualTarget(b->GetX(), b->GetY()), "set visual target");
	Check(Normalize(pointer->GetR(), 0) == Normalize(WorldAngle(2, 2, w - 1, h - 2), 0), "indicator angle");
	pointer->RemoveObject();
	if (wx && wy)
	{
		Check(a->FindObject(Find_Exclude(a), Find_Distance(5), Find_ID(Rock)) == b, "corner search");
		Check(a->FindObject(Find_Exclude(a), Find_InRect(-5, -5, 5, 5), Find_ID(Rock)) == b, "rectangle");
		Check(a->FindObject(Find_Exclude(a), Find_AtPoint(-3, -4), Find_ID(Rock)) == b, "shape");
		Check(WorldAngle(2, 2, w - 1, h - 2) == Angle(0, 0, -3, -4), "angle");
	}
	Check(ObjectCount(Find_ID(Rock), Find_InRect(-w, -h, 3 * w, 3 * h)) == 2, "no duplicates");
	// Cover thousands of periods. Check predicate calls too, since merely
	// deduplicating the result would still allow repeated scans.
	var huge = Find_InRect(-1000000, -1000000, 2000000, 2000000);
	var shapes = Find_AtRect(-1000000, -1000000, 2000000, 2000000);
	var visit = Find_Func("CountWrapVisit");
	visits = 0;
	Check(ObjectCount(Find_ID(Rock), huge, visit) == 2 && visits == 2, "large rectangle");
	visits = 0;
	Check(ObjectCount(Find_ID(Rock), shapes, visit) == 2 && visits == 2, "shape count");
	visits = 0;
	var matches = FindObjects(Find_ID(Rock), shapes, visit);
	Check(GetLength(matches) == 2 && visits == 2, "large shape query");
	visits = 0;
	Check(FindObject(Find_ID(Rock), shapes, visit) == matches[0] && visits == 1, "first shape stops early");
	visits = 0;
	var nested = Find_Func("CountNestedWrapVisit");
	Check(GetLength(FindObjects(Find_ID(Rock), shapes, nested)) == 2 && visits == 2, "nested shape visits");
	visits = 0;
	Check(ObjectCount(Find_ID(Rock), shapes, nested) == 2 && visits == 2, "nested shape count");
	visits = 0;
	var centers = FindObjects(Find_ID(Rock), huge, visit);
	Check(GetLength(centers) == 2 && visits == 2, "center list");
	visits = 0;
	Check(FindObject(Find_ID(Rock), huge, visit) == centers[0] && visits == 1, "first center stops early");
	Check(FindObject(Find_ID(Rock), huge, Sort_Distance(2, 2)) == a, "sorted center query");
	visits = 0;
	Check(FindObject(Find_ID(Rock), shapes, visit, Sort_Distance(2, 2)) == a && visits == 2, "large sorted query");
	Check(ObjectCount(Find_ID(Rock), Find_Distance(1000000)) == 2, "large radius");
	Check(ObjectCount(Find_ID(Rock), Find_InRect(-1000000, 2, 2000000, 1)) == 1, "wide row");
	Check(ObjectCount(Find_ID(Rock), Find_InRect(2, -1000000, 1, 2000000)) == 1, "tall column");
	// Sorting, overlapping filters and shape lists must also cross seams.
	if (wx)
	{
		b->SetPosition(w - 2, 2);
		var c = CreateObject(Rock, 20, 2);
		Check(a->FindObject(Find_Exclude(a), Find_ID(Rock), Sort_Distance()) == b, "nearest");
		var farthest = Sort_Reverse(Sort_Multiple(Sort_Distance(), Sort_Distance(1, 0)));
		Check(a->FindObject(Find_Exclude(a), Find_ID(Rock), farthest) == c, "nested distance sort");
		// The short line across the seam hits b and misses c on the longer route.
		var line = Find_OnLine(2, 2, w - 2, 2);
		var hits = FindObjects(Find_ID(Rock), Find_Exclude(a), line);
		Check(GetLength(hits) == 1 && hits[0] == b, "wrapped line");
		Check(ObjectCount(Find_ID(Rock), Find_Distance(7, 2, 2), Find_InRect(w - 4, 0, 8, 5)) == 2, "intersection");
		c->RemoveObject();
	}
	a->RemoveObject();
	b->RemoveObject();

	if (wx || wy)
	{
		var bx = w / 2, by = h / 3;
		if (wx) bx = 1;
		if (wy) by = 1;
		var brick = CreateObject(MovingBrick, bx, by);
		var mx = NormalizeX(bx - 3), my = NormalizeY(by - 2);
		Check(GBackSolid(mx, my), "solid mask");
		brick->SetPosition(w / 2, h / 2);
		Check(!GBackSolid(mx, my), "mask removal");
		brick->RemoveObject();
	}

	DrawMaterialQuad("Earth", 0, 30, 12, 30, 12, 50, 0, 50);
	if (wx) Check(GBackSolid(w + 4, 40), "terrain read");
	Check(!PathFree(w - 4, 40, 15, 40) == wx, "horizontal trace");
	DigFree(w + 4, 40, 3);
	Check(GBackSolid(4, 40) != wx, "terrain edit");

	DrawMaterialQuad("Rock", 30, 0, 50, 0, 50, 12, 30, 12);
	Check(!PathFree(40, h - 4, 40, 15) == wy, "vertical trace");
	if (wx && wy)
	{
		DrawMaterialQuad("Earth", -6, -6, 6, -6, 6, 6, -6, 6);
		Check(GBackSolid(w - 3, h - 3) && GBackSolid(3, 3), "corner polygon");
		ClearFreeRect(-8, -8, 16, 16);
		Check(!GBackSolid(w - 3, h - 3) && !GBackSolid(3, 3), "corner clear");
	}
	DrawMaterialQuad("Earth", 0, h / 2, w, h / 2, w, h / 2 + 25, 0, h / 2 + 25);
	// Stay clear of any remaining solid borders when testing a single axis.
	var x = w / 2, y = h / 3;
	if (wx) x = w - 2;
	if (wy) y = h - 2;
	runner = CreateObject(Rock, x, y);
	runner->SetPosition(x + px, y + py);
	Check(runner->GetX() == x && runner->GetY() == y, "teleport");
	if (wx) runner->SetXDir(30);
	if (wy) runner->SetYDir(30);
	ScheduleCall(nil, "GameCall", 2, 1, "CheckMovement");
}

func CheckMovement()
{
	if (LandscapeWrapX()) Check(runner && runner->GetX() < 12, "horizontal movement");
	if (LandscapeWrapY()) Check(runner && runner->GetY() < 12, "vertical movement");
	Log("WorldWrap OK x=%v y=%v", LandscapeWrapX(), LandscapeWrapY());
}

// Intercept the same local coordinates that would reach a held bow.
global func FxWrapAimControlControl(object crew, proplist fx, int ctrl, int x, int y)
{
	fx.x = x;
	fx.y = y;
	return true;
}

func CheckAim(int plr, object crew)
{
	var fx = AddEffect("WrapAimControl", crew, 1, 0);
	var w = LandscapeWidth(), h = LandscapeHeight();
	var x = crew->GetX(), y = crew->GetY();
	if (LandscapeWrapX())
	{
		// Without a flat view reference (e.g. planet), use the nearest target.
		PlayerControl(plr, CON_Aim, nil, w - 16, y, 100, false, CONS_Moved);
		Check(fx.x == -16 - x, "aim across seam");
		// The camera is one period ahead of the crew, looking at repeated copies.
		for (var dx in [-3 * w / 4, 3 * w / 4])
		{
			PlayerControl(plr, CON_Aim, nil, x + w + dx, y, 100, false, CONS_Moved, x + w, y);
			Check(fx.x == dx && fx.y == 0, "aim at selected horizontal copy");
		}
	}
	if (LandscapeWrapY())
	{
		PlayerControl(plr, CON_Aim, nil, x, y - h / 4, 100, false, CONS_Moved, x, y - h);
		Check(fx.x == 0 && fx.y == 3 * h / 4, "aim at selected vertical copy");
	}
	RemoveEffect(nil, crew, fx);
	Log("WorldWrap aim OK");
}

func InitializePlayer(int plr)
{
	var crew = GetCrew(plr);
	if (!crew) return;
	crew->SetPosition(24, LandscapeHeight() / 2 - 20);
	crew->SetLightRange(65, 30);
	// The cursor is assigned after InitializePlayer returns.
	ScheduleCall(nil, "GameCall", 1, 1, "CheckAim", plr, crew);
	SetPlayerZoomByViewRange(plr, LandscapeWidth() * 2, LandscapeHeight() * 2, PLRZOOM_Direct | PLRZOOM_Set);
}
