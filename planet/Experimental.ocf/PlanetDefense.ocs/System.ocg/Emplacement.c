#appendto Cannon
#appendto Catapult

// A magazine is a counter, not a container accessible from the inventory menu.
local rounds, mount_x, mount_y, feeding;

public func Mount(int side)
{
	SetEntrance(false);
	mount_x = GetX();
	mount_y = GetY();
	var dir = DIR_Right;
	if (side < 0) dir = DIR_Left;
	if (GetID() == Cannon) this->TurnCannon(dir, true); else SetDir(dir);
	rounds = 0;
	Refill(10);
	AddTimer("Recharge", 36 * 4);
	AddTimer("Anchor", 1);
}

private func Anchor()
{
	if (GetX() != mount_x || GetY() != mount_y) SetPosition(mount_x, mount_y);
	SetSpeed(0, 0);
	SetR(0);
}

protected func RejectCollect() { return !feeding; }
public func IsContainer() { return false; }
public func Collection2(object obj)
{
	if (!feeding) obj->Exit();
}
private func Recharge() { Refill(1); }

public func Refill(int amount)
{
	if (rounds >= 10) return false;
	rounds = Min(10, rounds + amount);
	DrawMagazine();
	return true;
}

private func DrawMagazine()
{
	for (var i = 0; i < 10; ++i)
	{
		var graphic = "Empty";
		if (i < rounds) graphic = nil;
		SetGraphics(graphic, DefenseLoad, i + 1, GFXOV_MODE_Base);
		SetObjDrawTransform(1000, 0, (i % 5 - 2) * 5500, 0, 1000, -25000 + (i / 5) * 5500, i + 1);
	}
}

private func TakeRound()
{
	if (!rounds) return nil;
	feeding = true;
	var rock = CreateContents(Rock);
	feeding = false;
	if (!rock) return nil;
	--rounds;
	DrawMagazine();
	return rock;
}

protected func Damage(int change)
{
	if (GetDamage() >= 120) return RemoveObject();
}
