/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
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
#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"
#include "control/C4GameParameters.h"

#include "c4group/C4Components.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "game/C4Application.h"
#include "gui/C4Gui.h"
#include "network/C4Network2.h"

// *** C4GameRes


C4GameRes::C4GameRes()
		: pNetRes(nullptr)
{

}

C4GameRes::C4GameRes(const C4GameRes &Res)
		: eType(Res.getType()), File(Res.File), pResCore(Res.getResCore()), pNetRes(Res.getNetRes())
{
	if (pResCore && !pNetRes)
		pResCore = new C4Network2ResCore(*pResCore);
}


C4GameRes::~C4GameRes()
{
	Clear();
}

C4GameRes &C4GameRes::operator = (const C4GameRes &Res)
{
	Clear();
	eType = Res.getType();
	File = Res.File;
	pResCore = Res.getResCore();
	pNetRes = Res.getNetRes();
	if (pResCore && !pNetRes)
		pResCore = new C4Network2ResCore(*pResCore);
	return *this;
}

void C4GameRes::Clear()
{
	eType = NRT_Null;
	File.clear();
	if (pResCore && !pNetRes)
		delete pResCore;
	pResCore = nullptr;
	pNetRes = nullptr;
}

void C4GameRes::SetFile(C4Network2ResType enType, const char *sznFile)
{
	assert(!pNetRes && !pResCore);
	eType = enType;
	File = sznFile ? sznFile : "";
}

void C4GameRes::SetResCore(C4Network2ResCore *pnResCore)
{
	assert(!pNetRes);
	pResCore = pnResCore;
	eType = pResCore->getType();
}

void C4GameRes::SetNetRes(C4Network2Res::Ref pnNetRes)
{
	Clear();
	pNetRes = pnNetRes;
	eType = pNetRes->getType();
	File = pNetRes->getFile();
	pResCore = &pNetRes->getCore();
}

void C4GameRes::CompileFunc(StdCompiler *pComp)
{
	bool deserializing = pComp->isDeserializer();
	// Clear previous data for compiling
	if (deserializing) Clear();
	// Core is needed to decompile something meaningful
	if (!deserializing) assert(pResCore);
	// De-/Compile core
	pComp->Value(mkPtrAdaptNoNull(const_cast<C4Network2ResCore * &>(pResCore)));
	// Compile: Set type accordingly
	if (deserializing)
		eType = pResCore->getType();
}

bool C4GameRes::Publish(C4Network2ResList *pNetResList)
{
	assert(isPresent());
	// Already present?
	if (pNetRes) return true;
	// determine whether it's loadable
	bool fAllowUnloadable = false;
	if (eType == NRT_Definitions) fAllowUnloadable = true;
	// Add to network resource list
	C4Network2Res::Ref pNetRes = pNetResList->AddByFile(File.c_str(), false, eType, -1, nullptr, fAllowUnloadable);
	if (!pNetRes) return false;
	// Set resource
	SetNetRes(pNetRes);
	return true;
}

bool C4GameRes::Load(C4Network2ResList *pNetResList)
{
	assert(pResCore);
	// Already present?
	if (pNetRes) return true;
	// Add to network resource list
	C4Network2Res::Ref pNetRes = pNetResList->AddByCore(*pResCore);
	if (!pNetRes) return false;
	// Set resource
	SetNetRes(pNetRes);
	return true;
}

bool C4GameRes::InitNetwork(C4Network2ResList *pNetResList)
{
	// Already initialized?
	if (getNetRes() || (pResCore && isPresent()))
		return true;
	// Present? [Host]
	if (isPresent())
	{
		// Publish on network
		if (!Publish(pNetResList))
		{
			LogFatal(FormatString(LoadResStr("IDS_NET_NOFILEPUBLISH"), getFile()).c_str());
			return false;
		}
	}
	// Got a core? [Client]
	else if (pResCore)
	{
		// Search/Load it
		if (!Load(pNetResList))
		{
			// Give some hints to why this might happen.
			const char *szFilename = pResCore->getFileName();
			const char *local_name = GetFilename(szFilename);
			const bool is_game_pack = eType == NRT_Definitions
				? SEqualNoCase(GetExtension(local_name), "ocd")
				: eType == NRT_System && SEqualNoCase(local_name, C4CFN_System);
			if (!pResCore->isLoadable() && !C4Game::Active().Parameters.isLeague() &&
			    !C4Application::Instance().isEditor && C4Application::Instance().pGUI && is_game_pack && !std::strpbrk(local_name, "\\:"))
			{
				C4Group local_group;
				// Resolve a local pack by name, never open a host-supplied path.
				if (C4Application::Instance().Reloc.Open(local_group, local_name))
				{
					const auto message = FormatString(LoadResStr("IDS_NET_JOINRESMISMATCH"), local_name);
					if (!C4Application::Instance().pGUI->ShowMessageModal(message.c_str(), LoadResStr("IDS_NET_JOINGAME"),
						C4GUI::MessageDialog::btnYes | C4GUI::MessageDialog::btnNo, C4GUI::Ico_Notify))
						return false;
					// Keep the host core for serialization, but don't advertise our local bytes as that resource.
					File = local_group.GetFullName();
					return true;
				}
			}
			if (!pResCore->isLoadable())
				if (pResCore->getType() == NRT_System)
					LogFatal(FormatString(LoadResStr("IDS_NET_NOSAMESYSTEM"), szFilename).c_str());
				else
					LogFatal(FormatString(LoadResStr("IDS_NET_NOSAMEANDTOOLARGE"), szFilename).c_str());
			// Should not happen
			else
				LogFatal(FormatString(LoadResStr("IDS_NET_NOVALIDCORE"), szFilename).c_str());
			return false;
		}
	}
	// Okay
	return true;
}

void C4GameRes::CalcHash()
{
	if (!pNetRes) return;
	pNetRes->CalculateSHA();
}

// *** C4GameResList

C4GameResList &C4GameResList::operator = (const C4GameResList &List)
{
	Clear();
	// Copy the list
	pResList.reserve(List.pResList.size());
	for (const auto &pRes : List.pResList)
		pResList.push_back(std::make_unique<C4GameRes>(*pRes));
	return *this;
}

C4GameRes *C4GameResList::iterRes(C4GameRes *pLast, C4Network2ResType eType)
{
	for (const auto &pRes : pResList)
		if (!pLast)
		{
			if (eType == NRT_Null || pRes->getType() == eType)
				return pRes.get();
		}
		else if (pLast == pRes.get())
			pLast = nullptr;
	return nullptr;
}

void C4GameResList::Clear()
{
	// clear them
	pResList.clear();
}

void C4GameResList::LoadFoldersWithLocalDefs(const char *szPath)
{
	// Scan path for folder names
	int32_t iBackslash;
	std::string szFoldername;
	C4Group hGroup;
#ifdef _WIN32
	// Allow both backward and forward slashes when searching because the path
	// may be given with forward slashes. We would skip loading some definitions
	// if we didn't handle this properly and the user would have no clue what was
	// going on. See also http://forum.openclonk.org/topic_show.pl?tid=905.
	char control[3] = { DirectorySeparator, AltDirectorySeparator, '\0' };
	const int32_t len = (int32_t)strlen(szPath);
	for (int32_t iPrev=0; (iBackslash = strcspn(szPath+iPrev, control) + iPrev) < len; iPrev = iBackslash + 1)
#else
	for (int32_t cnt=0; (iBackslash=SCharPos(DirectorySeparator,szPath,cnt)) > -1; cnt++)
#endif
	{
		// Get folder name
		szFoldername.assign(szPath, iBackslash);
		// Open folder
		if (SEqualNoCase(GetExtension(szFoldername.c_str()),"ocf"))
		{
			if (C4Application::Instance().Reloc.Open(hGroup, szFoldername.c_str()))
			{
				// Check for contained defs
				// do not, however, add them to the group set:
				//   parent folders are added by OpenScenario already!
				int32_t iContents;
				if ((iContents = C4Game::Active().GroupSet.CheckGroupContents(hGroup, C4GSCnt_Definitions)))
				{
					// Add folder to list
					CreateByFile(NRT_Definitions, szFoldername.c_str());
				}
				// Close folder
				hGroup.Close();
			}
			else
			{
				LogF("Internal WARNING: Could not inspect folder %s for definitions.", szFoldername.c_str());
			}
		}
	}
}

bool C4GameResList::Load(C4Group &hGroup, C4Scenario *pScenario, const char * szDefinitionFilenames)
{
	// clear any prev
	Clear();
	// no defs to be added? that's OK (LocalOnly)
	if (szDefinitionFilenames && *szDefinitionFilenames)
	{
		// add them
		std::string_view sDefinitionFilenames(szDefinitionFilenames);
		for (int32_t cseg=0; std::optional<std::string_view> szSegment = GetSection(sDefinitionFilenames,cseg,';'); ++cseg)
			if (!szSegment->empty())
				CreateByFile(NRT_Definitions, std::string(*szSegment).c_str());
	}

	LoadFoldersWithLocalDefs(!pScenario->Head.Origin.empty() ? pScenario->Head.Origin.c_str() : hGroup.GetFullName().c_str());

	// add System.ocg
	CreateByFile(NRT_System, C4CFN_System);
	// add all instances of Material.ocg, except those inside the scenario file
	C4Group *pMatParentGrp = nullptr;
	while ((pMatParentGrp = C4Game::Active().GroupSet.FindGroup(C4GSCnt_Material, pMatParentGrp)))
		if (pMatParentGrp != &C4Game::Active().ScenarioFile)
		{
			std::string MaterialPath = pMatParentGrp->GetFullName() + DirSep C4CFN_Material;
			CreateByFile(NRT_Material, MaterialPath.c_str());
		}
	// add global Material.ocg
	CreateByFile(NRT_Material, C4CFN_Material);
	// done; success
	return true;
}

C4GameRes *C4GameResList::CreateByFile(C4Network2ResType eType, const char *szFile)
{
	// Create & set
	auto pNewRes = std::make_unique<C4GameRes>();
	C4GameRes *pRes = pNewRes.get();
	pRes->SetFile(eType, szFile);
	// Add to list
	Add(std::move(pNewRes));
	return pRes;
}

C4GameRes *C4GameResList::CreateByNetRes(C4Network2Res::Ref pNetRes)
{
	// Create & set
	auto pNewRes = std::make_unique<C4GameRes>();
	C4GameRes *pRes = pNewRes.get();
	pRes->SetNetRes(pNetRes);
	// Add to list
	Add(std::move(pNewRes));
	return pRes;
}

bool C4GameResList::InitNetwork(C4Network2ResList *pNetResList)
{
	// Check all resources without attached network resource object
	for (const auto &pRes : pResList)
		if (!pRes->InitNetwork(pNetResList))
			return false;
	// Success
	return true;
}

void C4GameResList::CalcHashes()
{
	for (const auto &pRes : pResList)
		pRes->CalcHash();
}

bool C4GameResList::RetrieveFiles()
{
	// wait for all resources
	for (const auto &pRes : pResList)
	{
		if (pRes->isPresent() && !pRes->getNetRes())
			continue; // The player elected to use a mismatched local pack.
		const C4Network2ResCore &Core = *pRes->getResCore();
		std::string ResNameBuf = FormatString("%s: %s", LoadResStr("IDS_DLG_DEFINITION"), GetFilename(Core.getFileName()));
		if (!C4Application::Instance().Network.RetrieveRes(Core, C4NetResRetrieveTimeout, ResNameBuf.c_str()))
			return false;
	}
	return true;
}

void C4GameResList::Add(std::unique_ptr<C4GameRes> pRes)
{
	pResList.push_back(std::move(pRes));
}

void C4GameResList::CompileFunc(StdCompiler *pComp)
{
	bool deserializing = pComp->isDeserializer();
	// Clear previous data
	if (deserializing) Clear();
	// Compile resource count
	int32_t iResCount = pResList.size();
	pComp->Value(mkNamingCountAdapt(iResCount, "Resource"));
	// Create list
	if (deserializing)
		pResList.resize(iResCount);
	// Compile list
	pComp->Value(
	  mkNamingAdapt(
	    mkArrayAdaptMap(pResList.data(), iResCount, mkUniquePtrAdaptNoNull<C4GameRes>),
	    "Resource"));
}



// *** C4GameParameters

C4GameParameters::C4GameParameters() = default;

C4GameParameters::~C4GameParameters() = default;

void C4GameParameters::Clear()
{
	League.clear();
	LeagueAddress.clear();
	Rules.Clear();
	Goals.Clear();
	Scenario.Clear();
	GameRes.Clear();
	Clients.Clear();
	PlayerInfos.Clear();
	RestorePlayerInfos.Clear();
	Teams.Clear();
	ScenarioParameters.Clear();
}

bool C4GameParameters::Load(C4Group &hGroup, C4Scenario *pScenario, const char *szGameText, C4LangStringTable *pLang, const char *DefinitionFilenames, C4ScenarioParameters *pStartupScenarioParameters)
{
	// Clear previous data
	Clear();

	// Scenario
	Scenario.SetFile(NRT_Scenario, hGroup.GetFullName().c_str());

	// Additional game resources
	if (!GameRes.Load(hGroup, pScenario, DefinitionFilenames))
		return false;

	// Player infos (replays only)
	if (pScenario->Head.Replay)
		if (hGroup.FindEntry(C4CFN_PlayerInfos))
			PlayerInfos.Load(hGroup, C4CFN_PlayerInfos);

	// Savegame restore infos: Used for savegames to rejoin joined players
	if (hGroup.FindEntry(C4CFN_SavePlayerInfos))
	{
		// load to savegame info list
		RestorePlayerInfos.Load(hGroup, C4CFN_SavePlayerInfos,  pLang);
		// transfer counter to allow for additional player joins in savegame resumes
		PlayerInfos.SetIDCounter(RestorePlayerInfos.GetIDCounter());
		// in network mode, savegame players may be reassigned in the lobby
		// in any mode, the final player restoration will be done in InitPlayers()
		// dropping any players that could not be restored
	}

	// Load teams
	if (!Teams.Load(hGroup, pScenario, pLang))
		{ LogFatal(LoadResStr("IDS_PRC_ERRORLOADINGTEAMS")); return false; }

	// Compile data
	if (std::optional<std::string> Buf = hGroup.LoadEntryString(C4CFN_Parameters))
	{
		if (!CompileFromBuf_LogWarn<StdCompilerINIRead>(
		      mkNamingAdapt(mkParAdapt(*this, pScenario), "Parameters"),
		      *Buf,
		      C4CFN_Parameters))
			return false;
	}
	else
	{

		// Set default values
		StdCompilerNull DefaultCompiler;
		DefaultCompiler.Compile(mkParAdapt(*this, pScenario));

		// Set control rate default
		if (ControlRate < 0)
			ControlRate = C4Config::Active().Network.ControlRate;

		// network game?
		IsNetworkGame = C4Game::Active().NetworkActive;

		// Auto frame skip by options
		AutoFrameSkip = !!C4Config::Active().Graphics.AutoFrameSkip;

		// custom parameters from startup
		if (pStartupScenarioParameters) ScenarioParameters = *pStartupScenarioParameters;
	}


	// enforce league settings
	if (isLeague()) EnforceLeagueRules(pScenario);

	// Done
	return true;
}

void C4GameParameters::EnforceLeagueRules(C4Scenario *pScenario)
{
	Scenario.CalcHash();
	GameRes.CalcHashes();
	Teams.EnforceLeagueRules();
	AllowDebug = false;
	if (pScenario) MaxPlayers = pScenario->Head.MaxPlayerLeague;
	// forced league values in custom scenario parameters
	size_t idx=0; const C4ScenarioParameterDef *pdef; int32_t val;
	while ((pdef = C4Game::Active().ScenarioParameterDefs.GetParameterDefByIndex(idx++)))
		if ((val = pdef->GetLeagueValue()))
			ScenarioParameters.SetValue(pdef->GetID(), val, false);
}

bool C4GameParameters::Save(C4Group &hGroup, C4Scenario *pScenario)
{

	// Write Parameters.txt
	std::string ParData = DecompileToBuf<StdCompilerINIWrite>(
	                      mkNamingAdapt(mkParAdapt(*this, pScenario), "Parameters"));
	if (!hGroup.Add(C4CFN_Parameters, ParData, false, true))
		return false;

	// Done
	return true;
}

bool C4GameParameters::InitNetwork(C4Network2ResList *pResList)
{

	// Scenario & material resource
	if (!Scenario.InitNetwork(pResList))
		return false;

	// Other game resources
	if (!GameRes.InitNetwork(pResList))
		return false;

	// Done
	return true;
}

void C4GameParameters::CompileFunc(StdCompiler *pComp, C4Scenario *pScenario)
{
	pComp->Value(mkNamingAdapt(MaxPlayers,        "MaxPlayers",       !pScenario ? 0 : pScenario->Head.MaxPlayer));
	pComp->Value(mkNamingAdapt(AllowDebug,        "AllowDebug",       true));
	pComp->Value(mkNamingAdapt(IsNetworkGame,     "IsNetworkGame",    false));
	pComp->Value(mkNamingAdapt(IsEditor,          "IsEditor",         !!C4Application::Instance().isEditor));
	pComp->Value(mkNamingAdapt(ControlRate,       "ControlRate",      -1));
	pComp->Value(mkNamingAdapt(AutoFrameSkip,     "AutoFrameSkip",    false));
	pComp->Value(mkNamingAdapt(Rules,             "Rules",            !pScenario ? C4IDList() : pScenario->Game.Rules));
	pComp->Value(mkNamingAdapt(Goals,             "Goals",            !pScenario ? C4IDList() : pScenario->Game.Goals));
	pComp->Value(mkNamingAdapt(League,            "League",           ""));

	// These values are either stored separately (see Load/Save) or
	// don't make sense for savegames.
	if (!pScenario)
	{
		pComp->Value(mkNamingAdapt(LeagueAddress,   "LeagueAddress",    ""));

		pComp->Value(mkNamingAdapt(Scenario,        "Scenario"          ));
		pComp->Value(GameRes);

		pComp->Value(mkNamingAdapt(PlayerInfos,     "PlayerInfos"       ));
		pComp->Value(mkNamingAdapt(RestorePlayerInfos,"RestorePlayerInfos"));
		pComp->Value(mkNamingAdapt(Teams,           "Teams"             ));
	}

	pComp->Value(Clients);

	pComp->Value(mkNamingAdapt(ScenarioParameters, "ScenarioParameters"));

}

std::string C4GameParameters::GetGameGoalString() const
{
	// getting game goals from the ID list
	// unfortunately, names cannot be deduced before object definitions are loaded
	std::string sResult;
	C4ID idGoal;
	for (int32_t i=0; i<Goals.GetNumberOfIDs(); ++i)
		if ((idGoal = Goals.GetID(i))) if (idGoal != C4ID::None)
			{
				if (C4Game::Active().IsRunning)
				{
					C4Def *pDef = C4Id2Def(idGoal);
					if (pDef)
					{
						if (!sResult.empty()) sResult += ", ";
						sResult += pDef->GetName();
					}
				}
				else
				{
					if (!sResult.empty()) sResult += ", ";
					sResult += idGoal.ToString();
				}
			}
	// Max length safety
	if (sResult.size() > C4MaxTitle) sResult.resize(C4MaxTitle);
	// Compose desc string
	if (!sResult.empty())
		return FormatString("%s: %s", LoadResStr("IDS_MENU_CPGOALS"), sResult.c_str());
	else
		return LoadResStr("IDS_CTL_NOGOAL");
}
