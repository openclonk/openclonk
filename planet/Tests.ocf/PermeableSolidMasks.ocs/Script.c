
func InitializePlayer(int plr)
{
	GetPlayer(plr)->GetCrew(0)->CreateContents(Shovel);
	for (var elev in FindObjects(Find_ID(Elevator)))
		elev->CreateShaft(400);
}