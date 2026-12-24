/*--
		Get back goal
		Author: ck
		
		All players have to get back to the hut
--*/


#include Library_Goal

protected func Initialize()
{
	return inherited(...);
}

public func IsFulfilled()
{
	var cabin = FindObject(Find_ID(WoodenCabin));
	if (!cabin)
		return false;
	if (!GetPlayerCount() || GetEffect("IntIntro"))
		return false;

	for (var i = 0; i < GetPlayerCount(); ++i)
	{
		var plr = GetPlayerIDByIndex(i), obj;
		for (var j = 0; obj = GetPlayer(plr)->GetCrew(j); ++j)
			if (ObjectDistance(obj, cabin) > 80)
				return false;
	}

	return true;
}

public func GetDescription(int plr)
{
	var message;
	if (IsFulfilled())
		message = "$MsgGoalFulfilled$";
	else
		message = "$MsgGoalUnFulfilled$";
	return message;
}

public func Activate(int byplr)
{
	if (IsFulfilled())
		MessageWindow("$MsgGoalFulfilled$", GetPlayer(byplr));
	else
		MessageWindow("$MsgGoalUnFulfilled$", GetPlayer(byplr));
	return;
}

public func GetShortDescription(int plr)
{
	return "$GetBack$";
}

/*-- Proplist --*/
local Name = "$Name$";
