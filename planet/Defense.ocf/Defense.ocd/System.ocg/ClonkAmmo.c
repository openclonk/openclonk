/* Recharge callback in clonk if ammo has been used up */

#appendto Clonk

func Ejection()
{
	if (!Contents() && g_homebases && g_homebases[GetOwner()])
	{
		var player = GetPlayer(GetOwner());
		if (GetAlive() && player && player.Type == C4PT_User)
			g_homebases[GetOwner()]->OnNoAmmo(this);
	}
	return _inherited(...);
}

func ContentsDestruction()
{
	if (ContentsCount() <= 1 && g_homebases && g_homebases[GetOwner()])
	{
		var player = GetPlayer(GetOwner());
		if (GetAlive() && player && player.Type == C4PT_User)
			g_homebases[GetOwner()]->OnNoAmmo(this);
	}
	return _inherited(...);
}
