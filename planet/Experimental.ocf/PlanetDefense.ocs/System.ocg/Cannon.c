#appendto Cannon

public func ControlUseStart(object clonk, int x, int y)
{
	return ControlUseHolding(clonk, x, y);
}

public func ControlUseStop(object clonk, int x, int y)
{
	Trajectory->Remove(this);
	if (GetEffect("IntCooldown", this) || GetEffect("IntTurning", this)) return true;
	var rock = TakeRound();
	if (!rock) return true;
	DoFire(rock, clonk, Angle(0, 0, x, y, angPrec));
	rock->TrackRaiders(clonk);
	AddEffect("IntCooldown", this, 1, 1, this);
	return true;
}
