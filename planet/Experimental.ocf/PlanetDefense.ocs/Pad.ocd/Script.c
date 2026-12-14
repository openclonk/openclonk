local Kind, Machine, Side, occupied;

public func Setup(id def, int side)
{
	Kind = def;
	Side = side;
	ShowIcon();
	AddTimer("CheckMachine", 18);
}

private func ShowIcon()
{
	occupied = false;
	if (Kind == Cannon) SetGraphics("Cannon");
	else SetGraphics("Catapult");
}

public func Install(int plr)
{
	if (Machine) return false;
	Machine = CreateObjectAbove(Kind, 0, 4, plr);
	if (!Machine) return false;
	Machine->Mount(Side);
	SetGraphics(nil);
	occupied = true;
	return true;
}

private func CheckMachine()
{
	if (occupied && !Machine) ShowIcon();
}
