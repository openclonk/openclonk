// All test objects end up at one point. Both sector lists must then
// produce the same order as a global search, regardless of arrival order.
func CheckSectorOrder(object pending)
{
	var kinds = Find_Or(Find_ID(Rock), Find_ID(Wood));
	if (pending) kinds = Find_And(kinds, Find_Exclude(pending));
	var expected = FindObjects(kinds);
	for (var area in [Find_InRect(74, 74, 3, 3), Find_AtPoint(75, 75)])
	{
		var actual = FindObjects(kinds, area);
		if (GetLength(actual) != GetLength(expected) || FindObject(kinds, area) != expected[0])
			FatalError("Incorrect sector membership or first match");
		for (var i = 0; i < GetLength(expected); ++i)
			if (actual[i] != expected[i])
				FatalError("Sector order differs from main list");
	}
}

func Initialize()
{
	// Repeated insertions before the same definition exhaust the gaps in the ranks.
	var objects = [];
	for (var i = 0; i < 80; ++i)
	{
		var def = Rock;
		if (i % 2) def = Wood;
		var obj = CreateObject(def, 75, 75);
		obj->SetPosition(75, 75);
		PushBack(objects, obj);
	}
	CheckSectorOrder();
	for (var obj in objects)
		obj->SetPosition(175, 75);
	// Visit each object once, interleaving the two definitions.
	for (var j = 0; j < GetLength(objects); ++j)
		objects[(j * 17) % GetLength(objects)]->SetPosition(75, 75);
	CheckSectorOrder();
	// Changing Plane queues a resort. While it is pending, the remaining
	// sorted objects must keep their order across sector changes.
	objects[10].Plane = objects[10].Plane + 1;
	objects[11]->SetPosition(175, 75);
	objects[11]->SetPosition(75, 75);
	CheckSectorOrder(objects[10]);
	objects[10]->RemoveObject();
	objects[12]->SetCategory(objects[12]->GetCategory() | C4D_Foreground);
	objects[12]->SetPosition(175, 75);
	objects[12]->SetPosition(75, 75);
	objects[20]->RemoveObject();
	objects[45]->SetObjectStatus(C4OS_INACTIVE, false);
	objects[45]->SetObjectStatus(C4OS_NORMAL);
	// SetCategory also queues a resort. The pending object is temporarily
	// appended in its new sector until the end of the frame.
	CheckSectorOrder(objects[12]);
	ScheduleCall(nil, Scenario.CheckAfterResort, 2, 1, objects[12]);
}

func CheckAfterResort(object foreground)
{
	if (!foreground || !(foreground->GetCategory() & C4D_Foreground))
		FatalError("Missing foreground object");
	CheckSectorOrder();
	Log("Sector order passed");
}
