// The scenario overloads Rock, defines DefListTest_First twice and has two
// definitions without an ID. Only the last definition loaded for an ID stays,
// and the list is in reverse loading order, sorted by DefinitionPriority.
func Initialize()
{
	CheckDefinitions([770106, 770104, 770103, 770101]);
	Log("Definition list passed");
}

// Compares the list with the values of the definitions from this scenario, and
// returns the number of all definitions. tools/ci_reload.py calls this too.
public func CheckDefinitions(array expected_values)
{
	var defs = [], def, values = [], value, i;
	while (def = GetDefinition(GetLength(defs)))
	{
		PushBack(defs, def);
		// Not GetValue: that includes the value of components, such as Rock
		value = def->GetDefCoreVal("Value", "DefCore");
		if (Inside(value, 770100, 770199))
			PushBack(values, value);
	}
	var count = GetLength(defs);
	if (!DeepEqual(values, expected_values))
		FatalError(Format("Definitions are %v instead of %v", values, expected_values));
	// Any order of access has to return the same definitions.
	for (i = count - 1; i >= 0; --i)
	{
		if (GetDefinition(i) != defs[i])
			FatalError(Format("Definition %d differs", i));
		if (!defs[i].DefListTest_Appended)
			FatalError(Format("#appendto * skipped %i", defs[i]));
		if (i && (defs[i - 1].DefinitionPriority ?? 0) < (defs[i].DefinitionPriority ?? 0))
			FatalError(Format("%i is not sorted by priority", defs[i]));
	}
	for (i in [-1, -2147483647, count, count + 1, 2147483647])
		if (GetDefinition(i))
			FatalError(Format("GetDefinition(%d) is not nil", i));
	return count;
}
