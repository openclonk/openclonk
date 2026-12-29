/**
	Global functions used in correlation to Objects.ocd\Libraries.ocd\Flag.ocd
	
	@author Zapper
*/

// The state of all flags at the last redraw of all flags, nil if a single flag has been redrawn since.
static LIB_FLAG_LastRedraw;

// Returns the flagpole that is currently holding ownership of a specific point in the landscape.
global func GetFlagpoleForPosition(int x, int y)
{
	if (GetType(LIB_FLAG_FlagList) != C4V_Array)
		return;
	
	var oldest = nil;
	var oldest_time = 0;
	
	for (var flag in LIB_FLAG_FlagList)
	{
		// Safety in case this gets called during destruction of a flag.
		if (!flag) 
			continue;
		if (!flag->HasCoordinatesInControlArea(x + GetX(), y + GetY()))
			continue;

		if (oldest == nil || flag->GetFlagConstructionTime() < oldest_time)
		{
			oldest = flag;
			oldest_time = flag->GetFlagConstructionTime();
		}
	}
	return oldest;
}

// Returns the current owner that controls a certain point with a flagpole or NO_OWNER.
global func GetOwnerOfPosition(int x, int y)
{
	var flag = GetFlagpoleForPosition(x, y);
	if (!flag) 
		return NO_OWNER;
	return flag->GetOwner();
}

// Redraws all flag radiuses. If only_affected is set, flags are skipped if nothing which
// determines their markers has changed since the last redraw.
global func RedrawAllFlagRadiuses(bool only_affected)
{
	var state = GetFlagRedrawState(), changed_flags;
	if (only_affected)
		changed_flags = GetChangedFlags(LIB_FLAG_LastRedraw, state);
	for (var flag_state in state.flags)
	{
		var flag = flag_state[0];
		if (!flag || (changed_flags && flag->~IsUnaffectedByFlags(changed_flags)))
			continue;
		var construction_time = flag->~GetFlagConstructionTime();
		flag->RedrawFlagRadius();
		if (flag->~GetFlagConstructionTime() == construction_time)
			continue;
		// Redrawing increases equal construction times. The next flags must take that into account
		// now, and the previous ones at the next redraw, so forget the state of this flag.
		if (changed_flags)
			PushBack(changed_flags, flag);
		flag_state[1] = nil;
	}
	LIB_FLAG_LastRedraw = state;
	return;
}

// Returns everything that determines the markers: the alliances between the owners and the state of each flag.
global func GetFlagRedrawState()
{
	var owners = [], alliances = [], flags = [];
	for (var flag in LIB_FLAG_FlagList)
	{
		if (!flag)
			continue;
		var owner = flag->GetOwner();
		if (GetIndexOf(owners, owner) == -1)
			PushBack(owners, owner);
		PushBack(flags, [flag, [owner, flag->GetX(), flag->GetY(), flag->~GetFlagRadius(), flag->~GetFlagConstructionTime()]]);
	}
	// One number for each pair of owners, negative if they are hostile.
	for (var owner1 in owners)
		for (var owner2 in owners)
			if (owner1 != owner2)
			{
				var pair = (owner1 + 2) * 10000 + owner2 + 2;
				if (!IsAllied(owner1, owner2))
					pair = -pair;
				PushBack(alliances, pair);
			}
	return { alliances = alliances, flags = flags };
}

// Returns all flags which differ between two states and the calling flag, or nil if all flags must be redrawn.
global func GetChangedFlags(proplist old_state, proplist new_state)
{
	if (!old_state)
		return;
	for (var pair in new_state.alliances)
		if (GetIndexOf(old_state.alliances, -pair) != -1)
			return;
	var changed_flags = [], index = 0, old_flags = old_state.flags;
	for (var state in new_state.flags)
	{
		// New flags are appended, so flags without a match have been removed.
		while (index < GetLength(old_flags) && old_flags[index][0] != state[0])
			PushBack(changed_flags, old_flags[index++][0]);
		if (index >= GetLength(old_flags) || !DeepEqual(old_flags[index++][1], state[1]))
			PushBack(changed_flags, state[0]);
	}
	while (index < GetLength(old_flags))
		PushBack(changed_flags, old_flags[index++][0]);
	if (this && GetIndexOf(changed_flags, this) == -1)
		PushBack(changed_flags, this);
	return changed_flags;
}
