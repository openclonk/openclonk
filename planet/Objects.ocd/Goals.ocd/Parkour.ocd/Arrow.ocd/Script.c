/*-- Parkour arrow --*/

protected func Initialize()
{
	this["Visibility"] = VIS_Owner;
	return;
}

// Wave markers stay up for several seconds while the player moves.
public func ShowWave(object cursor, int x, int y, int duration)
{
	SetAction("Show", cursor);
	SetVisualTarget(x, y);
	SetClrModulation(RGBa(255, 50, 0, 128));
	AddTimer("UpdateWaveDirection", 3);
	ScheduleCall(this, "RemoveObject", duration);
}

private func UpdateWaveDirection()
{
	if (!SetVisualTarget(this.VisualTarget[0], this.VisualTarget[1]))
		RemoveObject();
}

public func SaveScenarioObject() { return false; }

/*-- Proplist --*/

local ActMap = {
		Show = {
			Prototype = Action,
			Name = "Show",
			Procedure = DFA_ATTACH,
			Length = 1,
			Delay = 0,
			X = 0,
			Y = 0,
			Wdt = 40,
			Hgt = 20,
			NextAction = "Show",
		},
};
local Name = "$Name$";
