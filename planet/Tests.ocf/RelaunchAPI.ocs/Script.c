// Exercise both initial placement and a real death through the relaunch rule.
static entered, released, counted, positioned, relaunched, died;

func Initialize()
{
	GetRelaunchRule()->SetDefaultRelaunchCount(3)->SetRespawnDelay(1);
	ScheduleCall(nil, "GameCall", 50, 1, "Restart");
	ScheduleCall(nil, "GameCall", 110, 1, "VerifyRelaunch");
}

func CheckParticipant(proplist player)
{
	if (!player || player != GetPlayerByIndex(0)) FatalError("Expected the current player");
}

func OnPlayerRelaunchCountChanged(proplist player)
{
	CheckParticipant(player);
	if (GetRelaunchRule()->GetPlayerRelaunchCount(player) != 3 - counted)
		FatalError("Wrong remaining relaunch count");
	++counted;
}

func OnPlayerRelaunch(proplist player, bool is_relaunch)
{
	CheckParticipant(player);
	if (is_relaunch != (relaunched > 0)) FatalError("Wrong relaunch phase");
	++relaunched;
}

func RelaunchPosition(proplist player, proplist team)
{
	CheckParticipant(player);
	if (!team || team != player->GetTeam()) FatalError("Wrong relaunch team");
	++positioned;
	return [LandscapeWidth() / 2, 50];
}

func OnClonkEnteredRelaunch(object clonk, proplist player)
{
	CheckParticipant(player);
	if (clonk->GetOwner() != player || !clonk->Contained()) FatalError("Relaunch entry");
	++entered;
}

func OnClonkLeftRelaunch(object clonk, proplist player)
{
	CheckParticipant(player);
	if (clonk->GetOwner() != player || clonk->Contained()) FatalError("Relaunch exit");
	++released;
}

func Restart()
{
	var player = GetPlayerByIndex(0);
	if (released != 1) FatalError("Initial release missing");
	player->GetCrew(0)->Kill(player->GetCrew(0), true);
}

func OnClonkDeath(object clonk, proplist killer)
{
	if (killer && killer != clonk->GetOwner()) FatalError("Wrong killer");
	++died;
}

func VerifyRelaunch()
{
	if (entered != 2 || released != 2 || counted != 2 || positioned != 2 || relaunched != 2 || died != 1)
		FatalError("Incomplete relaunch callbacks");
	Log("RelaunchAPI: verified");
}
