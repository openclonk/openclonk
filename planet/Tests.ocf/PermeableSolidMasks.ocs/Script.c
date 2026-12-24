
func InitializePlayer(proplist player)
{
	player->GetCrew(0)->CreateContents(Shovel);
	for (var elev in FindObjects(Find_ID(Elevator)))
		elev->CreateShaft(400);
}