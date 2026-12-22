global func TestClonkIsAiming() { return this.test_aiming; }

func Initialize()
{
	var clonk = CreateObject(Clonk, 100, 100);
	clonk->SetAction("Walk");
	for (var facing in [DIR_Left, DIR_Right])
	{
		clonk->SetDir(facing);
		for (var comdir = COMD_None; comdir <= COMD_UpLeft; ++comdir)
		{
			clonk->SetComDir(comdir);
			var expected = COMD_Left;
			if (facing == DIR_Right) expected = COMD_Right;
			if (ComDirLike(comdir, COMD_Right)) expected = COMD_Right;
			if (ComDirLike(comdir, COMD_Left)) expected = COMD_Left;
			if (clonk->GetDirection() != expected) FatalError("Incorrect walking direction");
		}
	}

	clonk->SetAction("Scale");
	clonk->SetDir(DIR_Left);
	clonk->SetComDir(COMD_Right);
	if (clonk->GetAction() != "Scale" || clonk->GetDirection() != COMD_Left)
		FatalError("Scaling must use facing instead of movement direction");
	clonk->SetAction("Walk");
	clonk->SetComDir(COMD_Right);
	clonk->SetTurnForced(DIR_Left);
	clonk->SetTurnType(0);
	var turn = GetEffect("IntTurn", clonk);
	clonk->FxIntTurnTimer(clonk, turn, 1);
	if (turn.curr_rot != 25 || turn.dir != COMD_Left) FatalError("Forced turn failed");
	clonk->SetTurnForced(-1);
	clonk->SetAction("Jump");
	clonk.IsAiming = Global.TestClonkIsAiming;
	clonk->FxIntTurnTimer(clonk, turn, 2);
	if (turn.curr_rot != 25) FatalError("Unexpected midair turn");
	clonk.test_aiming = true;
	clonk->FxIntTurnTimer(clonk, turn, 3);
	if (turn.curr_rot != 43 || turn.rot != 155) FatalError("Aiming turn failed");
	clonk->SetTurnType(1);
	for (var i = 4; i < 15; ++i)
		clonk->FxIntTurnTimer(clonk, turn, i);
	if (turn.curr_rot != 180) FatalError("Turn did not finish");

	clonk.PictureTransformation = Trans_Translate(1, 2, 3);
	clonk->GetCurrentWalkAnimation();
	if (!DeepEqual(clonk.PictureTransformation, clonk->GetID().PictureTransformation))
		FatalError("Walking did not restore the definition's portrait");
	if (ResetProperty("PictureTransformation", clonk))
		FatalError("Walking left a local portrait override");

	clonk->SetYDir(0);
	for (var speed in [0, 1, 9, 10])
	{
		clonk->SetXDir(speed);
		var anim = clonk->GetCurrentWalkAnimation();
		if (speed == 0 && anim != "Stand") FatalError("Expected Stand");
		if (speed > 0 && speed < 10 && anim != "Walk") FatalError("Expected Walk");
		if (speed == 10 && anim != "Run") FatalError("Expected Run");
	}
	var cabin = CreateObject(WoodenCabin, 150, 100);
	var container = CreateObject(Rock, 175, 100);
	if (!clonk->Enter(cabin) || clonk->GetCurrentWalkAnimation() != "Inside")
		FatalError("Expected Inside in a structure");
	clonk->Exit();
	if (!clonk->Enter(container) || clonk->GetCurrentWalkAnimation() != nil)
		FatalError("Unexpected walk animation in a non-structure");
	clonk->RemoveObject();
	Log("Clonk animation checks passed");
}
