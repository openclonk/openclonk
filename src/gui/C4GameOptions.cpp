/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */
// Custom game options and configuration dialog

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "gui/C4GameOptions.h"

#include "control/C4GameControl.h"
#include "game/C4Application.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "gui/C4GameLobby.h"
#include "gui/C4Startup.h"

// ----------- C4GameOptionsList::Option ----------------------------------------------------------------

C4GameOptionsList::Option::Option(C4GameOptionsList *pForDlg) :
	BaseClass(C4Rect(0, 0, 0, 0)), pForDlg(pForDlg), pPrimarySubcomponent(nullptr)
{}

void C4GameOptionsList::Option::InitOption(C4GameOptionsList *pForDlg)
{
	// post-call after initialization: Adds to list box and does initial update
	// add to listbox (will eventually get moved)
	pForDlg->AddElement(this);
	// first-time update
	Update();
}



// ----------- C4GameOptionsList::OptionHeading ----------------------------------------------------------------

C4GameOptionsList::OptionHeading::OptionHeading(class C4GameOptionsList *pForDlg, const char *szTitle)
	: Option(pForDlg), sTitle(szTitle ? szTitle : "")
{
	CStdFont &rFont = C4Application::Instance().GraphicsResource.CaptionFont;
	// space above (except for the first heading), text, line and space below
	const int32_t iSpaceAbove = pForDlg->GetFirst() ? 2*C4GUI_FormRowSpacing : C4GUI_FormRowSpacing;
	SetBounds(C4Rect(0, 0, pForDlg->GetItemWidth(), iSpaceAbove + rFont.GetFontHeight() + 4 + 1 + 2));
	InitOption(pForDlg);
}

void C4GameOptionsList::OptionHeading::DrawElement(C4TargetFacet &cgo)
{
	CStdFont &rFont = C4Application::Instance().GraphicsResource.CaptionFont;
	const int32_t x0 = cgo.TargetX + rcBounds.x, y1 = cgo.TargetY + rcBounds.y + rcBounds.Hgt - 3;
	const int32_t iTextY = y1 - 4 - rFont.GetFontHeight();
	C4Application::Instance().pDraw->TextOut(sTitle.c_str(), rFont, 1.0f, cgo.Surface, x0 + C4GUI_FormRowPadding, iTextY, C4GUI_FormPanelHeadingClr, ALeft);
	C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0 + C4GUI_FormRowPadding, y1, rcBounds.Wdt - 2*C4GUI_FormRowPadding, 1, C4GUI_FormPanelRuleClr, C4GUI_FormPanelRuleClr, C4GUI_FormPanelRuleClr, C4GUI_FormPanelRuleClr, nullptr);
}

// ----------- C4GameOptionsList::OptionNote ----------------------------------------------------------------

namespace
{
	const int32_t NoteLockWdt = 10, NotePadding = 8;
}

C4GameOptionsList::OptionNote::OptionNote(class C4GameOptionsList *pForDlg, const char *szText)
	: Option(pForDlg)
{
	CStdFont &rFont = C4Application::Instance().GraphicsResource.TextFont;
	const int32_t iWdt = pForDlg->GetItemWidth();
	const int32_t iTextWdt = std::max<int32_t>(20, iWdt - 2*C4GUI_FormRowPadding - 2*NotePadding - NoteLockWdt - NotePadding);
	int32_t iTextHgt;
	std::tie(sText, iTextHgt) = rFont.BreakMessage(szText, iTextWdt, true);
	SetBounds(C4Rect(0, 0, iWdt, C4GUI_FormRowSpacing + iTextHgt + 2*NotePadding + C4GUI_FormRowSpacing));
	InitOption(pForDlg);
}

void C4GameOptionsList::OptionNote::DrawElement(C4TargetFacet &cgo)
{
	CStdFont &rFont = C4Application::Instance().GraphicsResource.TextFont;
	const float x0 = cgo.TargetX + rcBounds.x + C4GUI_FormRowPadding, y0 = cgo.TargetY + rcBounds.y + C4GUI_FormRowSpacing;
	const float wdt = rcBounds.Wdt - 2*C4GUI_FormRowPadding, hgt = rcBounds.Hgt - 2*C4GUI_FormRowSpacing;
	C4GUI::DrawFormBox(cgo.Surface, x0, y0, wdt, hgt, C4GUI_FormNoteBGClr, C4GUI_FormNoteBorderClr);
	// lock: body and shackle
	const float lx = x0 + NotePadding, ly = y0 + NotePadding + rFont.GetFontHeight()/2.0f - 2;
	const uint32_t clr = C4GUI_FormNoteTextClr;
	C4GUI::DrawFormBox(cgo.Surface, lx, ly, NoteLockWdt, 7, 0, clr);
	C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, lx + 2, ly - 5, 1, 5, clr, clr, clr, clr, nullptr);
	C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, lx + NoteLockWdt - 3, ly - 5, 1, 5, clr, clr, clr, clr, nullptr);
	C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, lx + 2, ly - 6, NoteLockWdt - 4, 1, clr, clr, clr, clr, nullptr);
	C4Application::Instance().pDraw->TextOut(sText.c_str(), rFont, 1.0f, cgo.Surface, lx + NoteLockWdt + NotePadding, y0 + NotePadding, clr, ALeft);
}

// ----------- C4GameOptionsList::OptionDropdown ----------------------------------------------------------------

C4GameOptionsList::OptionDropdown::OptionDropdown(class C4GameOptionsList *pForDlg, const char *szCaption, bool fReadOnly)
		: Option(pForDlg), fReadOnly(fReadOnly)
{
	bool fIsPreGame = pForDlg->IsPreGame();
	bool fIsLobby = pForDlg->IsLobby();
	if (fIsLobby)
	{
		// lobby: one row of a settings list; the combo box draws the caption itself
		pCaption = nullptr;
		SetBounds(C4Rect(0, 0, pForDlg->GetItemWidth(), C4GUI_FormRowHgt));
		AddElement(pPrimarySubcomponent = pDropdownList = new C4GUI::ComboBox(GetContainedClientRect()));
		pDropdownList->SetListRowStyle(szCaption);
		pDropdownList->SetReadOnly(fReadOnly);
		pDropdownList->SetComboCB(new C4GUI::ComboBox_FillCallback<C4GameOptionsList::OptionDropdown>(this, &C4GameOptionsList::OptionDropdown::OnDropdownFill, &C4GameOptionsList::OptionDropdown::OnDropdownSelChange));
		InitOption(pForDlg);
		return;
	}
	CStdFont &rUseFont = fIsPreGame ? C4Startup::Get()->Graphics.BookFont : C4Application::Instance().GraphicsResource.TextFont;
	uint32_t dwFontClr = fIsPreGame ? C4StartupFontClr : fIsLobby ? C4GUI_FormPanelLabelClr : 0xffffffff;
	// get size of caption label
	fTabular = pForDlg->IsTabular();
	if (fTabular)
	{
		// tabular layout: Caption label width by largest caption on runtime; fixed 1/3rd on startup
		rUseFont.GetTextExtent(LoadResStr("IDS_NET_RUNTIMEJOIN"), iCaptWidth, iCaptHeight, true);
		if (pForDlg->IsPreGame())
		{
			fCaptionThird = true;
			iCaptWidth = pForDlg->GetItemWidth() * 1 / 3;
		}
		else
		{
			iCaptWidth = iCaptWidth * 5 / 4;
		}
	}
	else
	{
		rUseFont.GetTextExtent(szCaption, iCaptWidth, iCaptHeight, true);
	}
	// calc total height for component
	int iHorizontalMargin = 1;
	int iVerticalMargin = 1;
	int iComboMargin = 5;
	int iSelComboHgt = (fIsPreGame || fIsLobby) ? C4GUI::ComboBox::GetFormHeight() : C4GUI::ComboBox::GetDefaultHeight();
	SetBounds(C4Rect(0, 0, pForDlg->GetItemWidth(), (!fTabular) * (iCaptHeight + iVerticalMargin*2) + iVerticalMargin*2 + iSelComboHgt));
	C4GUI::ComponentAligner ca(GetContainedClientRect(), iHorizontalMargin, iVerticalMargin);
	// create subcomponents
	C4Rect rcCaption = fTabular ? ca.GetFromLeft(iCaptWidth, iCaptHeight) : ca.GetFromTop(iCaptHeight);
	if (fTabular) rcCaption.y = (GetBounds().Hgt - iCaptHeight) / 2; // centered next to the drop-down
	AddElement(pCaption = new C4GUI::Label(FormatString("%s:", szCaption).c_str(), rcCaption, ALeft, dwFontClr, &rUseFont, false, false));
	ca.ExpandLeft(-iComboMargin);
	AddElement(pPrimarySubcomponent = pDropdownList = new C4GUI::ComboBox(ca.GetAll()));
	pDropdownList->SetReadOnly(fReadOnly);
	pDropdownList->SetComboCB(new C4GUI::ComboBox_FillCallback<C4GameOptionsList::OptionDropdown>(this, &C4GameOptionsList::OptionDropdown::OnDropdownFill, &C4GameOptionsList::OptionDropdown::OnDropdownSelChange));
	if (fIsPreGame)
	{
		pDropdownList->SetFont(&rUseFont);
		pDropdownList->SetFormStyle(C4GUI::FormVariant::Subtle);
	}

	// final init
	InitOption(pForDlg);
}

void C4GameOptionsList::OptionDropdown::UpdateOwnPos()
{
	Option::UpdateOwnPos();
	LayoutSubcomponents();
}

void C4GameOptionsList::OptionDropdown::LayoutSubcomponents()
{
	// the list widens its rows when it hides its scroll bar: keep caption and drop-down filling the row
	if (!pDropdownList) return;
	if (!pCaption)
	{
		pDropdownList->SetBounds(GetContainedClientRect());
		return;
	}
	const int iHorizontalMargin = 1, iVerticalMargin = 1, iComboMargin = 5;
	C4GUI::ComponentAligner ca(GetContainedClientRect(), iHorizontalMargin, iVerticalMargin);
	const int32_t iUseCaptWidth = fCaptionThird ? GetBounds().Wdt / 3 : iCaptWidth;
	C4Rect rcCaption = fTabular ? ca.GetFromLeft(iUseCaptWidth, iCaptHeight) : ca.GetFromTop(iCaptHeight);
	if (fTabular) rcCaption.y = (GetBounds().Hgt - iCaptHeight) / 2; // centered next to the drop-down
	pCaption->SetBounds(rcCaption);
	ca.ExpandLeft(-iComboMargin);
	pDropdownList->SetBounds(ca.GetAll());
}



// ----------- C4GameOptionsList::OptionScenarioParameter----------------------------------------------------------------

C4GameOptionsList::OptionScenarioParameter::OptionScenarioParameter(class C4GameOptionsList *pForDlg, const class C4ScenarioParameterDef *parameter_def)
	: C4GameOptionsList::OptionDropdown(pForDlg, parameter_def->GetName(), !pForDlg->IsPreGame() && (!C4Application::Instance().Control.isCtrlHost() || C4Game::Active().C4S.Head.SaveGame)), ParameterDef(parameter_def), LastValue(0), LastValueValid(false)
{
	SetToolTip(parameter_def->GetDescription());
}

void C4GameOptionsList::OptionScenarioParameter::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	// Fill dropdown menuy with known possible options for this parameter
	size_t idx=0; const C4ScenarioParameterDef::Option *option;
	while ((option = ParameterDef->GetOptionByIndex(idx++)))
	{
		pFiller->AddEntry(option->Name.c_str(), option->Value);
	}
}

void C4GameOptionsList::OptionScenarioParameter::DoDropdownSelChange(int32_t idNewSelection)
{
	// runtime change needs to be synchronized
	if (!pForDlg->IsPreGame())
	{
		// change possible?
		if (!C4Application::Instance().Control.isCtrlHost()) return;
		// Then initiate an update of the parameters on all clients
		C4GameLobby::C4PacketSetScenarioParameter pck(ParameterDef->GetID(), idNewSelection);
		C4Application::Instance().Network.Clients.BroadcastMsgToClients(MkC4NetIOPacket(PID_SetScenarioParameter, pck));
	}
	// also process on host (and standalone pre-game)
	pForDlg->GetParameters()->SetValue(ParameterDef->GetID(), idNewSelection, false);
	if (pForDlg->IsPreGame()) Update();
}

void C4GameOptionsList::OptionScenarioParameter::Update()
{
	int32_t val=0;
	// display forced league value?
	bool fLeagueReadOnly = false;
	if (C4Config::Active().Network.LeagueServerSignUp && !fReadOnly && !pForDlg->IsPreGameSingle()) val = ParameterDef->GetLeagueValue();
	if (val)
		fLeagueReadOnly = true;
	else
		val = pForDlg->GetParameters()->GetValueByID(ParameterDef->GetID(), ParameterDef->GetDefault());
	if (!fReadOnly) pDropdownList->SetReadOnly(fLeagueReadOnly);
	// update data to currently set option
	if (LastValueValid && val == LastValue) return;
	const C4ScenarioParameterDef::Option *option = ParameterDef->GetOptionByValue(val);
	if (option)
		pDropdownList->SetText(option->Name.c_str());
	else
		pDropdownList->SetText(FormatString("%d", (int)val).c_str());
	LastValueValid = true;
	LastValue = val;
}



// ----------- C4GameOptionsList::OptionControlMode ----------------------------------------------------------------

// Unfortunately, the control mode cannot be changed in the lobby
C4GameOptionsList::OptionControlMode::OptionControlMode(class C4GameOptionsList *pForDlg)
		: C4GameOptionsList::OptionDropdown(pForDlg, LoadResStr("IDS_TEXT_CONTROLMODE"), !C4Application::Instance().Control.isCtrlHost() || !C4Application::Instance().Control.isNetwork() || !C4Application::Instance().Control.Network.IsEnabled())
{
	SetToolTip(LoadResStr("IDS_DESC_CHANGESTHEWAYCONTROLDATAI"));
}

void C4GameOptionsList::OptionControlMode::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	// change possible?
	if (!C4Application::Instance().Control.isNetwork() || !C4Application::Instance().Control.Network.IsEnabled() || !C4Application::Instance().Control.isCtrlHost()) return;
	// add possible modes
	pFiller->AddEntry(LoadResStr("IDS_NET_CTRLMODE_CENTRAL"), CNM_Central);
	pFiller->AddEntry(LoadResStr("IDS_NET_CTRLMODE_DECENTRAL"), CNM_Decentral);
}

void C4GameOptionsList::OptionControlMode::DoDropdownSelChange(int32_t idNewSelection)
{
	// change possible?
	if (!C4Application::Instance().Control.isNetwork() || !C4Application::Instance().Control.Network.IsEnabled() || !C4Application::Instance().Control.isCtrlHost()) return;
	// perform it
	C4Application::Instance().Network.SetCtrlMode(idNewSelection);
	// update for clients done by packet; host needs to set it manually
	Update();
}

void C4GameOptionsList::OptionControlMode::Update()
{
	const char *szControlMode;
	if (!C4Application::Instance().Control.isNetwork() || !C4Application::Instance().Control.Network.IsEnabled())
		szControlMode = LoadResStr("IDS_NET_NONET");
	else
	{
		switch (C4Application::Instance().Network.Status.getCtrlMode())
		{
		case CNM_Central: szControlMode = LoadResStr("IDS_NET_CTRLMODE_CENTRAL"); break;
		case CNM_Decentral: szControlMode = LoadResStr("IDS_NET_CTRLMODE_DECENTRAL"); break;
		default: szControlMode = LoadResStr("IDS_NET_CTRLMODE_NONE"); break;
		}
	}
	pDropdownList->SetText(szControlMode);
}


// ----------- C4GameOptionsList::OptionControlRate ----------------------------------------------------------------

C4GameOptionsList::OptionControlRate::OptionControlRate(class C4GameOptionsList *pForDlg)
		: C4GameOptionsList::OptionDropdown(pForDlg, LoadResStr("IDS_CTL_CONTROLRATE"), !C4Application::Instance().Control.isCtrlHost())
{
	SetToolTip(LoadResStr("IDS_CTL_CONTROLRATE_DESC"));
}

void C4GameOptionsList::OptionControlRate::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	for (int i = 1; i < std::min(C4MaxControlRate, 10); ++i)
		pFiller->AddEntry(FormatString("%d", i).c_str(), i);
}

void C4GameOptionsList::OptionControlRate::DoDropdownSelChange(int32_t idNewSelection)
{
	// adjust rate
	int32_t iNewRate = idNewSelection;
	if (!iNewRate || iNewRate == C4Application::Instance().Control.ControlRate) return;
	C4Application::Instance().Control.AdjustControlRate(iNewRate - C4Application::Instance().Control.ControlRate);
}

void C4GameOptionsList::OptionControlRate::Update()
{
	if (atoi(pDropdownList->GetText())
 == C4Application::Instance().Control.ControlRate) return;
	pDropdownList->SetText(FormatString("%d", C4Application::Instance().Control.ControlRate).c_str());
}


// ----------- C4GameOptionsList::OptionRuntimeJoin ----------------------------------------------------------------

C4GameOptionsList::OptionRuntimeJoin::OptionRuntimeJoin(class C4GameOptionsList *pForDlg)
		: C4GameOptionsList::OptionDropdown(pForDlg, LoadResStr("IDS_NET_RUNTIMEJOIN"), !C4Application::Instance().Network.isHost())
{
	SetToolTip(LoadResStr("IDS_NET_RUNTIMEJOIN_DESC"));
}

void C4GameOptionsList::OptionRuntimeJoin::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	pFiller->AddEntry(LoadResStr("IDS_NET_RUNTIMEJOINBARRED"), 0);
	pFiller->AddEntry(LoadResStr("IDS_NET_RUNTIMEJOINFREE"), 1);
}

void C4GameOptionsList::OptionRuntimeJoin::DoDropdownSelChange(int32_t idNewSelection)
{
	// adjust mode
	bool fAllowed = !!idNewSelection;
	C4Config::Active().Network.NoRuntimeJoin = !fAllowed;
	if (C4Game::Active().IsRunning) C4Application::Instance().Network.AllowJoin(fAllowed);
}

void C4GameOptionsList::OptionRuntimeJoin::Update()
{
	const char *szText;
	if (C4Config::Active().Network.NoRuntimeJoin)
		szText = LoadResStr("IDS_NET_RUNTIMEJOINBARRED");
	else
		szText = LoadResStr("IDS_NET_RUNTIMEJOINFREE");
	pDropdownList->SetText(szText);
}


// ----------- C4GameOptionsList::OptionTeamDist ----------------------------------------------------------------

C4GameOptionsList::OptionTeamDist::OptionTeamDist(class C4GameOptionsList *pForDlg)
		: C4GameOptionsList::OptionDropdown(pForDlg, LoadResStr("IDS_MSG_TEAMDIST"), !C4Application::Instance().Control.isCtrlHost())
{
	SetToolTip(LoadResStr("IDS_MSG_TEAMDIST_DESC"));
}

void C4GameOptionsList::OptionTeamDist::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	C4Game::Active().Teams.FillTeamDistOptions(pFiller);
}

void C4GameOptionsList::OptionTeamDist::DoDropdownSelChange(int32_t idNewSelection)
{
	// adjust team distribution
	C4Game::Active().Teams.SendSetTeamDist(C4TeamList::TeamDist(idNewSelection));
}

void C4GameOptionsList::OptionTeamDist::Update()
{
	std::string sOption = C4Game::Active().Teams.GetTeamDistString();
	pDropdownList->SetText(sOption.c_str());

}


// ----------- C4GameOptionsList::OptionTeamColors ----------------------------------------------------------------

C4GameOptionsList::OptionTeamColors::OptionTeamColors(class C4GameOptionsList *pForDlg)
		: C4GameOptionsList::OptionDropdown(pForDlg, LoadResStr("IDS_MSG_TEAMCOLORS"), !C4Application::Instance().Control.isCtrlHost())
{
	SetToolTip(LoadResStr("IDS_MSG_TEAMCOLORS_DESC"));
}

void C4GameOptionsList::OptionTeamColors::DoDropdownFill(C4GUI::ComboBox_FillCB *pFiller)
{
	pFiller->AddEntry(LoadResStr("IDS_MSG_ENABLED"), 1);
	pFiller->AddEntry(LoadResStr("IDS_MSG_DISABLED"), 0);
}

void C4GameOptionsList::OptionTeamColors::DoDropdownSelChange(int32_t idNewSelection)
{
	bool fEnabled = !!idNewSelection;
	C4Game::Active().Teams.SendSetTeamColors(fEnabled);
}

void C4GameOptionsList::OptionTeamColors::Update()
{
	pDropdownList->SetText(C4Game::Active().Teams.IsTeamColors() ? LoadResStr("IDS_MSG_ENABLED") : LoadResStr("IDS_MSG_DISABLED"));
}

// ----------- C4GameOptionsList -----------------------------------------------------------------------

C4GameOptionsList::C4GameOptionsList(const C4Rect &rcBounds, bool fActive, C4GameOptionsListSource source, C4ScenarioParameterDefs *param_defs, C4ScenarioParameters *params)
	: C4GUI::ListBox(rcBounds), source(source), param_defs(param_defs), params(params)
{
	// default parameter defs
	if (!IsPreGame())
	{
		if (!this->param_defs) this->param_defs = &C4Game::Active().ScenarioParameterDefs;
		if (!this->params) this->params = &C4Game::Active().Parameters.ScenarioParameters;
	}
	// initial option fill
	InitOptions();
	if (fActive) Activate();
}

void C4GameOptionsList::InitOptions()
{
	if (IsLobby())
	{
		InitLobbyOptions();
		return;
	}
	// create options for custom scenario parameters
	if (param_defs)
	{
		size_t idx = 0; const C4ScenarioParameterDef *def;
		while ((def = param_defs->GetParameterDefByIndex(idx++)))
			if (!def->IsAchievement()) // achievements are displayed in scenario selection. no need to repeat them here
				new OptionScenarioParameter(this, def);
	}
	// create lobby and runtime option selection components
	if (!IsPreGame())
	{
		new OptionControlMode(this);
		new OptionControlRate(this);
		if (C4Application::Instance().Network.isHost()) new OptionRuntimeJoin(this);
		if (!IsRuntime())
		{
			if (C4Game::Active().Teams.HasTeamDistOptions()) new OptionTeamDist(this);
			if (C4Game::Active().Teams.IsMultiTeams()) new OptionTeamColors(this);
		}
	}
}

void C4GameOptionsList::InitLobbyOptions()
{
	// lobby: a settings list grouped into scenario and network settings
	if (!C4Application::Instance().Control.isCtrlHost())
		new OptionNote(this, LoadResStr("IDS_MSG_ONLYHOSTCHANGESOPTIONS"));
	else if (C4Game::Active().C4S.Head.SaveGame && param_defs && param_defs->GetParameterDefByIndex(0))
		new OptionNote(this, LoadResStr("IDS_MSG_OPTIONSFIXEDINSAVEGAME"));
	// scenario parameters and team settings
	bool fHasScenarioOptions = C4Game::Active().Teams.HasTeamDistOptions() || C4Game::Active().Teams.IsMultiTeams();
	if (param_defs)
	{
		size_t idx = 0; const C4ScenarioParameterDef *def;
		while ((def = param_defs->GetParameterDefByIndex(idx++)))
			if (!def->IsAchievement()) fHasScenarioOptions = true;
	}
	if (fHasScenarioOptions)
	{
		new OptionHeading(this, LoadResStrNoAmp("IDS_DLG_SCENARIO"));
		if (param_defs)
		{
			size_t idx = 0; const C4ScenarioParameterDef *def;
			while ((def = param_defs->GetParameterDefByIndex(idx++)))
				if (!def->IsAchievement())
					new OptionScenarioParameter(this, def);
		}
		if (C4Game::Active().Teams.HasTeamDistOptions()) new OptionTeamDist(this);
		if (C4Game::Active().Teams.IsMultiTeams()) new OptionTeamColors(this);
	}
	// network settings
	new OptionHeading(this, LoadResStrNoAmp("IDS_DLG_NETWORK"));
	new OptionControlMode(this);
	new OptionControlRate(this);
	if (C4Application::Instance().Network.isHost()) new OptionRuntimeJoin(this);
}

void C4GameOptionsList::ClearOptions()
{
	C4GUI::Element *pFirst;
	while ((pFirst = GetFirst())) delete pFirst;
}

void C4GameOptionsList::Update()
{
	// update all option items
	for (Option *pItem = static_cast<Option *>(pClientWindow->GetFirst()); pItem; pItem = pItem->GetNext())
		pItem->Update();
}

void C4GameOptionsList::Activate()
{
	// register timer if necessary
	C4Application::Instance().Add(this);
	// force an update
	Update();
}

void C4GameOptionsList::Deactivate()
{
	// release timer if set
	C4Application::Instance().Remove(this);
}

void C4GameOptionsList::SetParameters(C4ScenarioParameterDefs *param_defs, C4ScenarioParameters *params)
{
	// update to new parameter set
	ClearOptions();
	this->param_defs = param_defs;
	this->params = params;
	InitOptions();
}

