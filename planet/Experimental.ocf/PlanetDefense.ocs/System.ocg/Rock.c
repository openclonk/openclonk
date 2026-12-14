#appendto Rock

public func TrackRaiders(object clonk)
{
	SetController(clonk->GetController());
	AddEffect("HitCheck", this, 1, 1, nil, nil, clonk);
}

protected func Hit(int x, int y)
{
	RemoveEffect("HitCheck", this);
	return _inherited(x, y, ...);
}

public func HitObject(object obj)
{
	if (obj->GetID() == Wipf) obj->DoEnergy(-60);
	else if (obj->GetID() == PlanetMeteor || obj->GetID() == DefenseBoomAttack) obj->OnProjectileHit(this);
	else return;
	RemoveObject();
}
