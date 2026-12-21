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
