/* A hit in flight prevents hatching. Only a terrain impact leaves a shell. */

local broken;

protected func Initialize()
{
	SetAction("Fall");
	SetComDir(COMD_None);
	SetYDir(22);
	AddTimer("Trail", 2);
}

private func Trail()
{
	CreateParticle("Fire", PV_Random(-6, 6), -5, PV_Random(-3, 3), -10, 16, Particles_Fire(), 4);
}

public func IsProjectileTarget() { return !broken; }
public func OnProjectileHit() { Burst(false); }
protected func Damage(int change) { if (change > 0) Burst(false); }
protected func Hit() { Burst(true); }
protected func ContactBottom() { Burst(true); }

private func Burst(bool landed)
{
	if (broken) return;
	broken = true;
	GameCall("DefenseBlast", this, 26);
	if (landed)
	{
		for (var i = 0; i < 4; ++i)
			CreateObject(MeteorShard, 0, 0)->Split(i);
		var wipf = CreateObject(Wipf, 0, -3);
		wipf->StartRaid();
	}
	RemoveObject();
}

local ActMap = {
	Fall = { Prototype = Action, Name = "Fall", Procedure = DFA_FLOAT, Speed = 240, Accel = 0, Decel = 0, Length = 1, Delay = 0, Wdt = 24, Hgt = 24, NextAction = "Fall" }
};
local Plane = 450;
