public func Split(int index)
{
	if (index) SetGraphics(Format("%d", index));
	var dir = [-1, 1, 1, -1][index];
	SetSpeed(dir * RandomX(9, 18), -RandomX(13, 28));
	SetRDir(dir * RandomX(5, 14));
	AddEffect("Shell", this, 1, 3, this);
}

private func FxShellTimer(object target, proplist fx, int time)
{
	if (time >= 90) return RemoveObject();
	if (time > 45) SetClrModulation(RGBa(255, 255, 255, (90 - time) * 255 / 45));
}
