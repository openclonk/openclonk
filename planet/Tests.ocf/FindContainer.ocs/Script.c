// Double negation deliberately forces the global search for comparison.
func CheckContents(object box)
{
	var reference = Find_Not(Find_Not(Find_Container(box)));
	var expected = FindObjects(reference);
	var actual = FindObjects(Find_Container(box));
	if (GetLength(actual) != GetLength(expected) || ObjectCount(Find_Container(box)) != GetLength(expected))
		FatalError("Wrong container count");
	if (FindObject(Find_Container(box)) != FindObject(reference))
		FatalError("Wrong first item");
	var sorted = FindObjects(Find_And(Find_Container(box), Find_ID(Rock)), Sort_Mass());
	for (var i = 0; i < GetLength(expected); ++i)
		if (actual[i] != expected[i] || sorted[i] != expected[i])
			FatalError("Wrong container order at %d", i);
}

// A predicate before Find_Container must still run for objects outside the box.
global func EnterDuringSearch(object box)
{
	return Enter(box);
}

// Record callback order independently of the order of the returned array.
global func RecordCandidate(array calls)
{
	PushBack(calls, this);
	return true;
}

// Compare native traversal with a script predicate that accepts every rock.
// Equal distances make changes to the encounter order observable.
func CheckTraversalOrder(array area)
{
	var calls = [];
	var expected = FindObjects(Find_ID(Rock), area, Find_Func("RecordCandidate", calls));
	var actual = FindObjects(Find_ID(Rock), area);
	if (GetLength(expected) != 2 || GetLength(actual) != 2)
		FatalError("Wrong number of rocks");
	if (actual[0] != expected[0] || actual[1] != expected[1])
		FatalError("Native traversal changed object order");
	if (FindObject(Find_ID(Rock), area, Sort_Distance(100, 100)) != expected[0])
		FatalError("Wrong first match for equal distances");
}

func CheckScriptFilters(object box)
{
	var expected = FindObjects(Find_Not(Find_Not(Find_Container(box))));
	var calls = [];
	var filter = Find_Func("RecordCandidate", calls);
	var items = FindObjects(Find_And(Find_Container(box), filter), Sort_Mass());
	if (GetLength(calls) != 2 || calls[0] != expected[0] || calls[1] != expected[1])
		FatalError("Wrong callback order");
	if (items[0] != expected[0] || items[1] != expected[1])
		FatalError("Wrong order after a script filter");
	SetLength(calls, 0);
	if (FindObject(Find_ID(Rock), Find_Container(box), Find_Not(Find_Not(filter))) != expected[0] || GetLength(calls) != 1)
		FatalError("Did not stop at the first matching object");
	SetLength(calls, 0);
	if (ObjectCount(Find_Container(box), filter) != 2 || calls[0] != expected[0] || calls[1] != expected[1])
		FatalError("Wrong callback order when counting");
}

// Deliberately mutate the inventory to check snapshot iteration.
global func SwapCandidate(object leaving, object entering)
{
	leaving->Exit();
	entering->Enter(Contained());
	return true;
}

func Initialize()
{
	var box = CreateObject(Lorry, 100, 100);
	CheckContents(box);
	var first = box->CreateContents(Rock);
	CheckContents(box);
	var second = box->CreateContents(Rock);
	CheckTraversalOrder(Find_Exclude(box));
	CheckTraversalOrder(Find_InRect(0, 0, 200, 200));
	box->ScrollContents();
	CheckScriptFilters(box);
	CheckContents(box);
	first->SetObjectStatus(C4OS_INACTIVE, false);
	CheckContents(box);
	first->SetObjectStatus(C4OS_NORMAL);
	CheckContents(box);
	second->Exit();
	CheckContents(box);
	if (ObjectCount(Find_Or(Find_Container(box), Find_NoContainer()), Find_ID(Rock)) != 2)
		FatalError("Container in disjunction incorrectly narrowed the search");
	if (FindObject(Find_ID(Rock), Find_Exclude(first), Find_Func("EnterDuringSearch", box), Find_Container(box)) != second)
		FatalError("Skipped a script predicate that changes containment");
	CheckContents(box);
	second->SetObjectLayer(second);
	if (box->ObjectCount(Find_Container(box)) != 1 || box->FindObject(Find_Container(box)) != first)
		FatalError("Ignored implicit layer filter");
	second->SetObjectLayer(nil);
	if (box->FindObject(Find_ID(Rock), Find_Container(box), Find_Exclude(first)) != second)
		FatalError("Wrong filtered item");
	var old = FindObjects(Find_Container(box));
	var extra = CreateObject(Rock, 100, 100);
	var matches = FindObjects(Find_Container(box), Find_Func("SwapCandidate", old[1], extra));
	if (GetLength(matches) != 1 || matches[0] != old[0] || extra->Contained() != box)
		FatalError("Search visited a new or departed inventory item");
	Log("Container searches passed");
	ScheduleCall(nil, Scenario.TestSectionReload, 2, 1);
}

// Section changes destroy the current candidate, earlier matches and pending
// candidates immediately, unlike ordinary deferred object removal.
global func ReloadOnSecondCandidate(array calls)
{
	PushBack(calls, true);
	if (GetLength(calls) == 2 && !LoadScenarioSection("main"))
		FatalError("Section reload failed");
	return true;
}

func TestSectionReload()
{
	var box = CreateObject(Lorry, 100, 100);
	box->CreateContents(Rock, 3);
	var calls = [];
	var matches = FindObjects(Find_Container(box), Find_Func("ReloadOnSecondCandidate", calls));
	if (GetLength(calls) != 2 || GetLength(matches))
		FatalError("Stale container match after section reload");
	Log("Container section reload passed");
}

// Double negation keeps the reference on the ordinary list/sector traversal.
func CheckOwnerOrder(int plr, array area)
{
	var owner = Find_Owner(plr);
	var scan = Find_Not(Find_Not(owner));
	var expected = FindObjects(Find_Not(Find_Not(Find_ID(Rock))), scan, area);
	var actual = FindObjects(owner, area, Find_ID(Rock));
	if (GetLength(expected) != GetLength(actual) || ObjectCount(Find_ID(Rock), owner, area) != GetLength(expected))
		FatalError("Wrong owner count");
	for (var i = 0; i < GetLength(expected); ++i)
		if (expected[i] != actual[i])
			FatalError("Owner index changed object order");
	if (FindObject(Find_ID(Rock), owner, area) != FindObject(Find_Not(Find_Not(Find_ID(Rock))), scan, area))
		FatalError("Owner index changed first match");
}

global func AcquireDuringSearch(object target, int plr)
{
	if (this != target) return false;
	SetOwner(plr);
	return true;
}

func CheckDefinitionOrder(id def, array area)
{
	var scan = Find_Not(Find_Not(Find_ID(def)));
	var expected = FindObjects(scan, area);
	var actual = FindObjects(area, Find_ID(def));
	if (GetLength(expected) != GetLength(actual) || ObjectCount(Find_ID(def), area) != GetLength(expected))
		FatalError("Wrong definition count");
	for (var i = 0; i < GetLength(expected); ++i)
		if (expected[i] != actual[i])
			FatalError("Definition index changed object order");
	if (FindObject(Find_ID(def), area) != FindObject(scan, area))
		FatalError("Definition index changed first match");
}

func InitializePlayer(int plr)
{
	var a = CreateObject(Rock, 115, 100, plr);
	var b = CreateObject(Rock, 20, 100);
	var c = CreateObject(Rock, 115, 100, plr);
	var area = Find_InRect(-10, 0, 200, 200);
	if (FindObject(Find_ID(Rock), Find_Func("AcquireDuringSearch", b, plr), Find_Owner(plr)) != b)
		FatalError("Skipped a script predicate that changes ownership");
	CheckOwnerOrder(plr, Find_AnyLayer());
	CheckOwnerOrder(plr, area);
	a->SetPosition(20, 100);
	CheckOwnerOrder(plr, area);
	CheckOwnerOrder(plr, Find_Distance(25, 20, 100));
	b->SetObjectStatus(C4OS_INACTIVE, false);
	CheckOwnerOrder(plr, area);
	b->SetOwner(NO_OWNER);
	b->SetObjectStatus(C4OS_NORMAL);
	c->SetOwner(NO_OWNER);
	if (ObjectCount(Find_ID(Rock), Find_Or(Find_Owner(plr), Find_Exclude(a))) != ObjectCount(Find_ID(Rock)))
		FatalError("Owner in disjunction incorrectly narrowed the search");
	CheckOwnerOrder(plr, area);
	a->RemoveObject();
	CheckOwnerOrder(plr, Find_AnyLayer());
	Log("Owner searches passed");

	// Check immediately, before the engine resorts changed definitions.
	CheckDefinitionOrder(Rock, Find_AnyLayer());
	b->ChangeDef(Wood);
	CheckDefinitionOrder(Rock, area);
	CheckDefinitionOrder(Wood, area);
	b->SetPosition(110, 100);
	b->ChangeDef(Rock);
	CheckDefinitionOrder(Rock, area);
	CheckDefinitionOrder(Rock, Find_AnyLayer());
	b->SetObjectStatus(C4OS_INACTIVE, false);
	CheckDefinitionOrder(Rock, area);
	b->SetObjectStatus(C4OS_NORMAL);
	CheckDefinitionOrder(Rock, area);
	// An inherited definition is not the direct prototype tested by Find_ID.
	b.Prototype = { Prototype = Rock };
	CheckDefinitionOrder(Rock, area);
	CheckDefinitionOrder(Rock, Find_AnyLayer());
	b.Prototype = Rock;
	CheckDefinitionOrder(Rock, area);
	Log("Definition searches passed");

	// OCF also includes living clonks outside the player crew list.
	var first = CreateObject(Clonk, 115, 100, plr);
	var second = CreateObject(Clonk, 20, 100, plr);
	var any = Find_AnyLayer(), owner = Find_Owner(plr);
	CheckCrewOrder(any, any);
	CheckCrewOrder(owner, area);
	first->SetPosition(20, 100);
	second->SetOwner(NO_OWNER);
	CheckCrewOrder(owner, any);
	CheckCrewOrder(any, area);
	second->SetOwner(plr);
	CheckCrewOrder(owner, area);
	first->SetObjectStatus(C4OS_INACTIVE, false);
	CheckCrewOrder(any, area);
	first->SetObjectStatus(C4OS_NORMAL);
	CheckCrewOrder(owner, any);
	second->Kill();
	if (second->GetAlive()) FatalError("Crew test expected a dead clonk");
	CheckCrewOrder(any, any);
	CheckCrewOrder(owner, area);
	if (!FindObject(Find_OCF(OCF_CrewMember | OCF_Collectible), Find_Not(Find_OCF(OCF_CrewMember))))
		FatalError("Combined OCF mask incorrectly required crew");
	second->SetAlive(true);
	CheckCrewOrder(owner, area);
	CheckCrewOrder(any, any);
	Log("Crew searches passed");
}

func CheckCrewOrder(array owner, array area)
{
	var crew = Find_OCF(OCF_CrewMember);
	var scan = Find_Not(Find_Not(crew));
	var scan_owner = Find_Not(Find_Not(owner));
	var expected = FindObjects(scan, scan_owner, area);
	var actual = FindObjects(owner, Find_And(area, crew));
	if (GetLength(expected) != GetLength(actual) || ObjectCount(crew, owner, area) != GetLength(expected))
		FatalError("Wrong crew count");
	for (var i = 0; i < GetLength(expected); ++i)
		if (expected[i] != actual[i])
			FatalError("Crew index changed object order");
	if (FindObject(crew, owner, area) != FindObject(scan, scan_owner, area))
		FatalError("Crew index changed first match");
}
