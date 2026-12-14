#appendto Catapult

protected func DoFire(object clonk, int power)
{
	var rock = TakeRound();
	if (!rock)
	{
		Trajectory->Remove(this);
		return;
	}
	_inherited(clonk, power, ...);
	rock->TrackRaiders(clonk);
}
