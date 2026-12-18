// Distributed under the ISC license. See COPYING.
// Match combat.py's 104-frame schedule in a single continuous world.

static results;

func BeginSeries(array distances)
{
	if (results || !GetLength(distances)) return false;
	results = [];
	var fx = AddEffect("SwordSeries", nil, 1, 1);
	fx.distances = distances;
	fx.index = 0;
	return true;
}

func SeriesResult(int index)
{
	return results[index];
}

global func ReplaceSwordCrew(int player, int x)
{
	var old = GetCrew(player);
	var fresh = CreateObject(Clonk, x, 105, player);
	fresh->MakeCrewMember(player);
	SetCursor(player, fresh);
	var item = old->FindContents(Sword);
	if (item) item->RemoveObject();
	old->RemoveObject();
	return fresh;
}

global func FxSwordSeriesTimer(object target, proplist fx, int time)
{
	var phase = time % 104;
	if (time == 1)
	{
		fx.player = GetPlayerByIndex(0, C4PT_User);
		if (!CreateScriptPlayer("Enemy", 0xff0000, nil, CSPF_NoEliminationCheck))
			return FX_Execute_Kill;
	}
	if (time == 4)
	{
		fx.enemy = GetPlayerByName("Enemy");
		fx.actor = GetCrew(fx.player);
		fx.victim = GetCrew(fx.enemy);
		if (!SetHostility(fx.player, fx.enemy, true, true)) return FX_Execute_Kill;
	}
	var actor = fx.actor, victim = fx.victim;
	if (phase == 4)
	{
		ClearFreeRect(50, 10, 300, 150);
		if (!DrawMaterialQuad("Earth", 50,120, 350,120, 350,150, 50,150)) return FX_Execute_Kill;
		actor->SetPosition(100, 105);
		victim->SetPosition(180, 105);
		fx.sword = actor->CreateContents(Sword);
	}
	if (phase == 24)
	{
		fx.start_x = actor->GetX();
		fx.start_y = actor->GetY();
		if (!actor->SetCommand("MoveTo", nil, 180 - fx.distances[fx.index], 110))
			return FX_Execute_Kill;
	}
	if (phase == 84)
	{
		fx.x = actor->GetX();
		fx.y = actor->GetY();
		fx.tx = victim->GetX();
		fx.ty = victim->GetY();
		fx.before = victim->GetEnergy();
		if (fx.sword->Contained() != actor || fx.sword->RejectUse(actor)) return FX_Execute_Kill;
		if (!fx.sword->ControlUse(actor, fx.tx - fx.x, fx.ty - fx.y)) return FX_Execute_Kill;
	}
	if (!phase)
	{
		if (ObjectCount(Find_ID(Clonk)) != 2 || ObjectCount(Find_ID(Sword)) != 1 || fx.before != 50)
			return FX_Execute_Kill;
		results[fx.index] = Format("%v", [time,
			fx.start_x, fx.start_y, fx.x, fx.y, fx.tx, fx.ty, fx.before, victim->GetEnergy(), victim->GetAlive()]);
		if (++fx.index == GetLength(fx.distances)) return FX_Execute_Kill;
		fx.actor = ReplaceSwordCrew(fx.player, 100);
		fx.victim = ReplaceSwordCrew(fx.enemy, 180);
	}
	return FX_OK;
}
