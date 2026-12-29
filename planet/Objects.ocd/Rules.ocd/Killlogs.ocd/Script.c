/*-- Kill logs --*/

func Initialize()
{
	// Only one at a time.
	if (ObjectCount(Find_ID(GetID())) > 1) 
		return RemoveObject();
}

public func Activate(int by_plr)
{
	MessageWindow(this.Description, GetPlayer(by_plr));
	return true;
}

func OnClonkDeath(object clonk, proplist killer)
{
	var victim = clonk && clonk->GetOwner();
	if (!victim || !victim->GetName()) return;
	ScheduleCall(this, "OnClonkDeathEx", 1, 0, clonk, victim, killer);
	return _inherited(clonk, killer, ...);
}

// parameters: clonk, owner, killed_by
global func GetAdditionalPlayerRelaunchString(){return _inherited(...);} // dummy

public func OnClonkDeathEx(object clonk, proplist victim, proplist killer)
{
	if (!victim || !victim->GetName())
		return;
	var name = "Clonk";
	if (clonk)
		name = clonk.Prototype->GetName();
	// Assert there are three StringTbl entries for each.
	var which_one = Random(3) + 1;
	var log = "";
	if (!killer || !killer->GetName())
		log = Format(Translate(Format("KilledByGaia%d", which_one)), victim->GetTaggedName(), name);
	else if (victim == killer)
		log = Format(Translate(Format("Selfkill%d", which_one)), victim->GetTaggedName(), name);
	else if (!victim->Hostile(killer))
		log = Format(Translate(Format("Teamkill%d", which_one)), victim->GetTaggedName(), name, killer->GetTaggedName());
	else
		log = Format(Translate(Format("KilledByPlayer%d", which_one)), victim->GetTaggedName(), name, killer->GetTaggedName());
	
	if (IsActiveRelaunchRule())
	{
		var relaunches = GetRelaunchRule()->GetPlayerRelaunchCount(victim);
		if (relaunches != nil)
		{
			var msg = "";
			if (relaunches < 0) // Player eliminated.
				msg = Format("$MsgFail$", victim->GetTaggedName());
			else if (relaunches == 0) // Last relaunch.
				msg = Format("$MsgRelaunch0$", victim->GetTaggedName());
			else if (relaunches == 1) // One relaunch remaining.
				msg = Format("$MsgRelaunch1$", victim->GetTaggedName());
			else // Multiple relaunches remaining.
				msg = Format("$MsgRelaunchX$", victim->GetTaggedName(), relaunches);
			log = Format("%s %s", log, msg);
		}
	}
	
	// This is also not a global function, but that is okay. So..
	// get additional strings from goals/rules ("%s is now king!!")
	for (var goal in FindObjects(Find_Or(Find_Category(C4D_Goal), Find_Category(C4D_Rule))))
	{
		var other = goal->~GetAdditionalPlayerRelaunchString(clonk, victim, killer);
		if (other)
			log = Format("%s %s", log, other);
	}
	
	// Get additional stuff from scenario.
	var other = GameCall("GetAdditionalPlayerRelaunchString", clonk, victim, killer);
	if (other)
		log = Format("%s %s", log, other);
	
	// Also allow global callback function to add to death messages.
	other = GetAdditionalPlayerRelaunchString(clonk, victim, killer);
	if (other)
		log = Format("%s, %s", log, other);
		
	Log(log);
	return;
}

local Name = "$Name$";
local Description = "$Description$";
local Visibility = VIS_Editor;
local EditorPlacementLimit = 1; // Rules are to be placed only once
