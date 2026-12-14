#appendto Wipf

local recovering;

public func StartRaid()
{
	RemoveEffect("IntActivity", this);
	SetClrModulation(RGB(58, 255, 64));
	SetAction("Jump");
	recovering = 0;
	AddTimer("Charge", 2);
}

public func IsCarryHeavy() { return false; }

private func Charge()
{
	if (!GetAlive()) return RemoveTimer("Charge");
	if (recovering > 0)
	{
		recovering -= 2;
		return;
	}
	var target = FindObject(Find_Or(Find_And(Find_ID(StoneDoor), Find_Not(Find_Func("IsOpen"))),
		Find_ID(Idol)), Sort_Distance());
	if (!target) return;
	var dx = WorldDeltaX(GetX(), target->GetX());
	var dir = Sign(dx);
	if (!dir) dir = 1;
	if (dir < 0) SetDir(DIR_Left); else SetDir(DIR_Right);
	// Strike the first obstacle on the charge, then recoil before pursuing again.
	var victim = FindObject(Find_AtRect(Min(0, dir * 10), -5, 11, 10),
		Find_NoContainer(), Find_Or(Find_ID(Clonk), Find_ID(Cannon), Find_ID(Catapult), Find_ID(StoneDoor), Find_ID(Idol)), Sort_Distance());
	if (victim)
	{
		if (victim->GetAlive()) victim->DoEnergy(-9);
		else victim->DoDamage(18);
		Sound("Animals::Wipf::Aroof");
		SetAction("Jump");
		SetComDir(COMD_Stop);
		SetSpeed(-dir * 25, -19);
		recovering = 30;
		return;
	}
	if (GetContact(-1) & CNAT_Bottom)
	{
		if (GetAction() != "Walk") SetAction("Walk");
		if (GBackSolid(dir * 6, 0)) Jump(10, -22);
	}
	SetComDir(COMD_Right);
	if (dir < 0) SetComDir(COMD_Left);
}

protected func Death(int killer)
{
	RemoveTimer("Charge");
	ScheduleCall(this, "RemoveObject", 45);
	return _inherited(killer, ...);
}
