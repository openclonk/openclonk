#appendto DefenseBoomAttack

// Use the normal guided flight, but keep the castle foundation intact.
private func DoFireworks(int killer)
{
	SetKiller(killer);
	GameCall("DefenseBlast", this, 35);
	RemoveObject();
}
