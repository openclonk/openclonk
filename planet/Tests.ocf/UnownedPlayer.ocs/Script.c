func InitializePlayer(proplist player)
{
	var goal = CreateObject(Goal_DeathMatch);
	goal->InitializePlayer(player);
	goal->SetKillStreakCount(player.ID, 3);
	var victim = CreateObject(Clonk, 10, 10, NO_OWNER);
	goal->OnClonkDeath(victim, nil);
	goal->SetKillStreakCount(NO_OWNER, 9);
	goal->DoKillCount(NO_OWNER, 1);
	if (goal->GetDeathCount(player.ID) || goal->GetKillStreakCount(player.ID) != 3 || goal->GetKillCount(player.ID))
		FatalError("Unowned victim changed the last player's scores");
	goal->OnClonkDeath(victim, player);
	if (goal->GetKillCount(player.ID) != 1) FatalError("Valid killer lost credit");

	var flag = CreateObject(Flagpole, 30, 30, NO_OWNER);
	var gold = CreateObject(GoldBar, 20, 20, NO_OWNER);
	if (FindBase(nil, 0) || FindBase(NO_OWNER, 0)) FatalError("Missing player has a base");
	if (GetLength(flag->GetBuyMenuEntries(victim)) || flag->DoBuy(Bread, player.ID, NO_OWNER, victim))
		FatalError("Missing account purchased goods");
	if (flag->DoSell(gold, NO_OWNER) || !gold) FatalError("Uncredited sale consumed goods");

	var action = {Function = "wait", Time = 5};
	UserAction->EvaluateAction(action, flag, nil, NO_OWNER, "player");
	UserAction->EvaluateAction(action, flag, nil, player.ID, "player");
	if (!action._contexts[0] || !action._contexts[player.ID] || action._contexts[0] == action._contexts[player.ID])
		FatalError("Unowned action shares player progress");
	// Simulate a delayed kill credited to a positive ID no longer in the round.
	var defense = CreateObject(Goal_Defense);
	var wealth = player->GetWealth();
	victim.Bounty = 7;
	victim.Score = 3;
	defense->OnRocketDeath(victim, GetPlayer(player.ID + 100));
	if (player->GetWealth() != wealth + 7 || defense->GetScore() != 3)
		FatalError("Missing killer prevented bounty sharing or scoring");
	defense->RemoveObject();
	Log("UnownedPlayer: verified");
}
