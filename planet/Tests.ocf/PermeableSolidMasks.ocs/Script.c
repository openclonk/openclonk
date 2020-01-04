func InitializePlayer(proplist player)
{
	player->GetCrew(0)->CreateContents(Shovel);
	for (var elev in FindObjects(Find_ID(Elevator)))
		elev->CreateShaft(400);
}

static const PlayerStart1 = {
	Knowledge = [Elevator]
};
static const PlayerStart2 = {
	Crew = [[Clonk, 2]]
};
static const PlayerStarts = [PlayerStart1, PlayerStart2, PlayerStart2, PlayerStart2];
