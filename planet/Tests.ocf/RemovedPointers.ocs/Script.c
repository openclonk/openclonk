// Removing an object must reset every engine pointer to it. Each way to
// reference an object is tested on its own, because one reference would
// otherwise hide that another one was overlooked.

static const TEST_Kinds = 17;

static holders;

func Initialize()
{
	// Remove the targets by script, by moving them to the inactive list, by
	// removing their container, and from within their own destruction.
	for (var way = 0; way < 4; ++way)
		for (var kind = 0; kind < TEST_Kinds; ++kind)
			TestPointer(kind, way);
	TestContents();
	// The section change keeps inactive objects.
	holders = [];
	for (var kind = 0; kind < TEST_Kinds; ++kind)
	{
		var holder = CreateHolder(), target = CreateTarget();
		SetPointer(kind, holder, target);
		holder->SetObjectStatus(C4OS_INACTIVE, false);
		PushBack(holders, holder);
	}
	// Removed objects are deleted at most 255 frames later.
	ScheduleCall(nil, Scenario.TestSectionChange, 300);
}

func TestSectionChange()
{
	var kept = holders;
	if (!LoadScenarioSection("main")) FatalError("Section change failed");
	for (var kind = 0; kind < TEST_Kinds; ++kind)
	{
		if (!kept[kind]) FatalError("Inactive object was lost");
		CheckPointer(kind, kept[kind]);
		kept[kind]->SetObjectStatus(C4OS_NORMAL);
		CheckPointer(kind, kept[kind]);
	}
	ScheduleCall(nil, Scenario.CheckAll, 300, 1, kept);
}

func CheckAll(array kept)
{
	for (var kind = 0; kind < TEST_Kinds; ++kind)
		CheckPointer(kind, kept[kind]);
	Log("Removed pointers passed");
}

func CreateHolder() { return CreateObject(Clonk, 100, 50, NO_OWNER); }
func CreateTarget() { return CreateObject(Shovel, 150, 50, NO_OWNER); }

func TestPointer(int kind, int way)
{
	// The last kind changes the container of the target.
	if (way == 2 && kind == 16) return;
	var holder = CreateHolder(), target = CreateTarget();
	if (way == 2) target->Enter(CreateObject(Chest, 200, 50, NO_OWNER));
	if (way == 3)
	{
		target.test_args = [kind, holder];
		target.Destruction = Scenario.PointAtDyingObject;
	}
	else
		SetPointer(kind, holder, target);
	if (way == 1)
		target->SetObjectStatus(C4OS_INACTIVE, true);
	else if (way == 2)
		target->Contained()->RemoveObject();
	else
		target->RemoveObject();
	if (way != 1 && target) FatalError(Format("Target was not removed, kind %d, way %d", kind, way));
	CheckPointer(kind, holder, way == 1);
	// The holder keeps working with the pointers it has left.
	holder->DoEnergy(-1);
	ScheduleCall(nil, Scenario.CheckLater, 300, 1, kind, holder);
}

// Called in the target
func PointAtDyingObject()
{
	Scenario->SetPointer(this.test_args[0], this.test_args[1], this);
}

func CheckLater(int kind, object holder)
{
	CheckPointer(kind, holder);
	holder->RemoveObject();
}

func SetPointer(int kind, object holder, object target)
{
	if (kind == 0) holder->SetActionTargets(target);
	if (kind == 1) holder->SetActionTargets(nil, target);
	if (kind == 2) holder->SetObjectLayer(target);
	if (kind == 3) holder->SetCommand("Follow", target);
	if (kind == 4) holder->SetCommand("PushTo", nil, 0, 0, target);
	// Not the first command of the list.
	if (kind == 5) { holder->SetCommand("Follow", target); holder->AddCommand("Wait"); }
	if (kind == 6) AddEffect("Pointer", holder, 1, 0, target);
	// Not the first effect of the list.
	if (kind == 7) { AddEffect("Pointer", holder, 1, 0, target); AddEffect("Other", holder, 200); }
	if (kind == 8) holder->SetGraphics(nil, nil, 1, GFXOV_MODE_ObjectPicture, nil, nil, target);
	if (kind == 9) holder.test_mesh = holder->AttachMesh(target, "pos_hand1", "main");
	if (kind == 10) holder.test_anim = holder->PlayAnimation("Walk", 11, [C4AVP_R, 0, 1000, target], Anim_Const(1000));
	if (kind == 11)
	{
		// Animation weight
		holder->PlayAnimation("Walk", 11, Anim_Const(0), Anim_Const(1000));
		holder.test_anim = holder->PlayAnimation("Jump", 11, Anim_Const(0), [C4AVP_R, 0, 1000, target]);
	}
	if (kind == 12) holder->CreateMenu(Rock, target);
	if (kind == 13)
	{
		holder->CreateMenu(Rock, holder);
		holder->AddMenuItem("%s", "Test", Rock, 0, nil, nil, 4, target);
	}
	if (kind == 14)
	{
		// Internal menu showing the contents of the target
		holder->SetCommand("Get", target, 0, 0, nil, 2);
		holder->ExecuteCommand();
	}
	if (kind == 15) AddEffect("Pointer", nil, 1, 0, target);
	if (kind == 16) target->Enter(holder);
}

// Script values are reset before the engine pointers when an object is
// removed, so only a deactivated target ends effects that call it.
func CheckPointer(int kind, object holder, bool deactivated)
{
	var bad = false;
	if (kind == 0) bad = holder->GetActionTarget(0) != nil;
	if (kind == 1) bad = holder->GetActionTarget(1) != nil;
	if (kind == 2) bad = holder->GetObjectLayer() != nil;
	if (kind == 3) bad = holder->GetCommand(1) != nil;
	if (kind == 4) bad = holder->GetCommand(4) != nil;
	if (kind == 5) bad = holder->GetCommand(1, 1) != nil;
	if (kind == 6 || kind == 7) bad = deactivated && GetEffect("Pointer", holder) != nil;
	if (kind == 8) bad = holder->SetClrModulation(0xffffffff, 1);
	if (kind == 9) bad = holder.test_mesh == nil || holder->DetachMesh(holder.test_mesh);
	if (kind == 15)
	{
		bad = deactivated && GetEffect("Pointer") != nil;
		RemoveEffect("Pointer");
	}
	if (kind == 16) bad = holder->ContentsCount() != 0;
	if (bad) FatalError(Format("Pointer of kind %d to a removed object", kind));
	// Menus and animations do not show their pointers: let them use it.
	if (kind >= 12 && kind <= 14) { holder->GetMenuSelection(); holder->CloseMenu(); }
	if (kind == 10 || kind == 11) holder->GetAnimationPosition(holder.test_anim);
}

// Contents of a removed container leave it or are removed with it.
func TestContents()
{
	for (var exit = 0; exit < 2; ++exit)
	{
		var outer = CreateObject(Chest, 100, 50, NO_OWNER);
		var inner = outer->CreateContents(Chest);
		var item = inner->CreateContents(Rock);
		inner->RemoveObject(exit);
		if (outer->ContentsCount() != exit || !item != !exit || (item && item->Contained() != outer))
			FatalError("Contents were not moved to the outer container");
		outer->RemoveObject(exit);
		if (item && item->Contained()) FatalError("Item is still contained");
	}
}
