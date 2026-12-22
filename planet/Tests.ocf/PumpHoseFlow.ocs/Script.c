static hose_pump, hose_feed, hose_receiver, hose_materials, hose_selection, hose_menu;

protected func Initialize()
{
	CreateObject(Rule_NoPowerNeed);
	hose_feed = CreateObjectAbove(MetalBarrel, 38, 178, NO_OWNER);
	hose_receiver = CreateObjectAbove(MetalBarrel, 382, 178, NO_OWNER);
	hose_pump = CreateObjectAbove(Pump, 210, 142, NO_OWNER);

	AttachHose(hose_feed, PIPE_STATE_Source, [94, 89], [142, 89]);
	AttachHose(hose_receiver, PIPE_STATE_Drain, [326, 89], [278, 89]);
	hose_materials = [Water, Oil, Lava, Acid, nil];
	SetHoseFeed(BoundBy(SCENPAR_FlowMaterial, 1, GetLength(hose_materials)));
	OpenHoseMaterialButtons();
	ScheduleCall(nil, "RefreshHoseFeed", 12, 0x7fffffff);
}

protected func InitializePlayer(int player)
{
	GetPlayer(player)->SetFoW(false);
	SetPlayerZoomByViewRange(player, LandscapeWidth(), LandscapeHeight(), PLRZOOM_Direct);
	var crew = GetPlayer(player)->GetCrew(0);
	crew->SetPosition(210, 108);
	crew->MakeInvincible();
}

private func AttachHose(object barrel, string state, array corner_a, array corner_b)
{
	var kit = CreateObject(Pipe, barrel->GetX(), barrel->GetY(), NO_OWNER);
	kit->ConnectPipeTo(hose_pump, state);
	var line = kit->AddLineConnectionTo(barrel);
	line->SetVertexXY(0, barrel->GetX(), barrel->GetY());
	line->SetVertexXY(1, corner_a[0], corner_a[1]);
	line->AddVertex(corner_b[0], corner_b[1]);
	line->AddVertex(hose_pump->GetX(), hose_pump->GetY());
}

private func OpenHoseMaterialButtons()
{
	var menu = {
		Style = GUI_Multiple,
		Left = "100%-26.5em", Right = "100%-0.5em",
		Top = "0.5em", Bottom = "5em"
	};
	for (var i = 0; i < GetLength(hose_materials); ++i)
	{
		var liquid = hose_materials[i];
		var button = {
			ID = i + 1,
			Left = Format("%dem", i * 5), Right = Format("%dem-0.25em", (i + 1) * 5),
			Bottom = "2em",
			BackgroundColor = HoseButtonColor(i + 1 == hose_selection),
			OnMouseIn = GuiAction_SetTag("Hover"),
			OnMouseOut = GuiAction_SetTag("Std"),
			OnClick = GuiAction_Call(Scenario, "SetHoseFeed", i + 1)
		};
		if (liquid)
		{
			button.Icon = {Style = GUI_IgnoreMouse, Left = "0.2em", Right = "1.55em", Symbol = liquid};
			button.Label = {Style = GUI_IgnoreMouse | GUI_TextVCenter, Left = "1.65em", Text = liquid->GetName()};
		}
		else
		{
			button.Right = "100%";
			button.Style = GUI_TextHCenter | GUI_TextVCenter;
			button.Text = "$NoInput$";
		}
		menu[Format("Material%d", i + 1)] = button;
	}
	menu.Outlet = {
		Left = "100%-10em", Top = "2.25em", Bottom = "4.25em",
		Style = GUI_TextHCenter | GUI_TextVCenter,
		BackgroundColor = HoseButtonColor(false),
		OnMouseIn = GuiAction_SetTag("Hover"),
		OnMouseOut = GuiAction_SetTag("Std"),
		OnClick = GuiAction_Call(Scenario, "ToggleHoseOutlet"),
		Text = "$DisconnectOutlet$"
	};
	hose_menu = GuiOpen(menu);
}

public func ToggleHoseOutlet()
{
	if (!hose_pump || !hose_receiver) return;
	var kit = hose_pump->GetDrainPipe();
	var line = kit && kit->GetConnectedLine();
	if (!line) return;
	var connected = line->GetConnectedObject(hose_pump) == hose_receiver;
	if (connected)
	{
		kit->CutLineConnection(hose_receiver);
		GuiUpdate({Outlet = {Text = "$ReconnectOutlet$"}}, hose_menu);
	}
	else if (line->IsConnectedTo(kit, true))
	{
		kit->AddLineConnectionTo(hose_receiver);
		GuiUpdate({Outlet = {Text = "$DisconnectOutlet$"}}, hose_menu);
	}
	hose_pump->CheckState();
}

private func HoseButtonColor(bool selected)
{
	if (selected) return {Std = 0xf0235671, Hover = 0xff32748d};
	return {Std = 0xe0202632, Hover = 0xff424e5e};
}

public func SetHoseFeed(int selection)
{
	if (!Inside(selection, 1, GetLength(hose_materials)) || selection == hose_selection) return;
	if (!hose_feed || !hose_receiver || !hose_pump) return;
	var previous = hose_selection;
	hose_selection = selection;
	hose_feed->RemoveLiquid();
	RefreshHoseFeed();
	hose_pump->CheckState();
	if (hose_menu)
	{
		GuiUpdate({BackgroundColor = HoseButtonColor(false)}, hose_menu, previous, nil);
		GuiUpdate({BackgroundColor = HoseButtonColor(true)}, hose_menu, selection, nil);
	}
}

global func RefreshHoseFeed()
{
	if (!hose_feed || !hose_receiver || !hose_pump || !hose_selection) return;
	var held = hose_receiver->HasLiquid();
	var kit = hose_pump->GetDrainPipe();
	var arriving;
	if (kit && kit->GetConnectedObject(hose_pump) == hose_receiver)
		arriving = hose_pump->GetPendingDrainMaterial();
	if (held && (hose_receiver->GetLiquidAmount() >= 200 || (arriving && held->GetLiquidType() != arriving)))
	{
		hose_receiver->RemoveLiquid();
		if (arriving) hose_pump->CheckState();
	}
	var liquid = hose_materials[hose_selection - 1];
	if (!liquid) return;
	var material = liquid->GetLiquidType();
	if (hose_feed->GetLiquidAmount() < 150) hose_feed->PutLiquid(material);
}
