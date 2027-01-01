/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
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

/* Main class to run the game */

#include "C4Include.h"
#include "game/C4ViewProjection.h"
#include "game/C4GameScript.h"
#include "config/C4Config.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"
#ifdef OC_PLATFORM_WEB
#include <emscripten.h>
#endif
#include "C4ForbidLibraryCompilation.h"
#include "game/C4Game.h"

#include "C4Version.h"
#include "c4group/C4PackCache.h"
#include "control/C4GameControl.h"
#include "control/C4GameParameters.h"
#include "control/C4GameSave.h"
#include "control/C4PlayerControl.h"
#include "control/C4PlayerInfo.h"
#include "control/C4Record.h"
#include "control/C4RoundResults.h"
#include "editor/C4Console.h"
#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Viewport.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4Shader.h"
#include "graphics/C4Surface.h"
#include "gui/C4ChatDlg.h"
#include "gui/C4GameLobby.h"
#include "gui/C4GameMessage.h"
#include "gui/C4GameOverDlg.h"
#include "gui/C4LoaderScreen.h"
#include "gui/C4MessageInput.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "gui/C4Startup.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4MapScript.h"
#include "landscape/C4MassMover.h"
#include "landscape/C4Material.h"
#include "landscape/C4PXS.h"
#include "landscape/C4Particles.h"
#include "landscape/C4Sky.h"
#include "landscape/C4SolidMask.h"
#include "landscape/C4Texture.h"
#include "landscape/C4Weather.h"
#include "landscape/fow/C4FoW.h"
#include "lib/C4Random.h"
#include "lib/C4Stat.h"
#include "lib/StdMesh.h"
#include "network/C4League.h"
#include "network/C4Network2Dialogs.h"
#include "network/C4Network2Reference.h"
#include "network/C4Network2Stats.h"
#include "object/C4Command.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "object/C4ObjectCom.h"
#include "object/C4ObjectInfo.h"
#include "object/C4ObjectMenu.h"
#include "platform/C4FileMonitor.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"
#include "player/C4PlayerScript.h"
#include "player/C4RankSystem.h"
#include "script/C4AulDebug.h"
#include "script/C4AulExec.h"
#include "script/C4Effect.h"

#include <unordered_map>

class C4GameSec1Timer : public C4ApplicationSec1Timer
{
public:
	C4GameSec1Timer() { C4Application::Instance().Add(this); }
	~C4GameSec1Timer() override { C4Application::Instance().Remove(this); }
	void OnSec1Timer() override;
};

C4Game::C4Game():
		pParameters(std::make_unique<C4GameParameters>()),
		pStartupScenarioParameters(std::make_unique<C4ScenarioParameters>()),
		pRoundResults(std::make_unique<C4RoundResults>()),
		pScenarioParameterDefs(std::make_unique<C4ScenarioParameterDefs>()),
		pGlobalSoundModifier(std::make_unique<C4Value>()),
		Parameters(*pParameters),
		StartupScenarioParameters(*pStartupScenarioParameters),
		Clients(Parameters.Clients),
		Teams(Parameters.Teams),
		PlayerInfos(Parameters.PlayerInfos),
		RestorePlayerInfos(Parameters.RestorePlayerInfos),
		RoundResults(*pRoundResults),
		ScenarioParameterDefs(*pScenarioParameterDefs),
		Input(C4Application::Instance().Control.Input),
		pMessageInput(std::make_unique<C4MessageInput>()),
		pWeather(std::make_unique<C4Weather>()),
		pMassMover(std::make_unique<C4MassMoverSet>()),
		pPXS(std::make_unique<C4PXSSystem>()),
		pParticles(std::make_unique<C4ParticleSystem>()),
		pDefinitions(std::make_unique<C4DefList>()),
		pMapScript(std::make_unique<C4MapScriptHost>()),
		pMaterialMap(std::make_unique<C4MaterialMap>()),
		pTextureMap(std::make_unique<C4TextureMap>()),
		pLandscape(std::make_unique<C4Landscape>()),
		pObjects(std::make_unique<C4GameObjects>()),
		pPlayers(std::make_unique<C4PlayerList>()),
		pMouseControl(std::make_unique<C4MouseControl>()),
		MessageInput(*pMessageInput),
		Weather(*pWeather),
		MassMover(*pMassMover),
		PXS(*pPXS),
		Particles(*pParticles),
		Definitions(*pDefinitions),
		MapScript(*pMapScript),
		MaterialMap(*pMaterialMap),
		TextureMap(*pTextureMap),
		Landscape(*pLandscape),
		Objects(*pObjects),
		Players(*pPlayers),
		MouseControl(*pMouseControl),
		MultiMouse(*this),
		KeyboardInput(C4KeyboardInput_Init()),
		pSec1Timer(std::make_unique<C4GameSec1Timer>()),
		GlobalSoundModifier(*pGlobalSoundModifier)
{
	MaterialMap.pPXS = &PXS;
	Default();
}

C4Game::~C4Game()
{
	// make sure no startup gfx remain loaded
	C4Startup::Unload();
}

bool C4Game::InitDefs()
{
	int32_t def_count = 0;
	Log(LoadResStr("IDS_PRC_INITDEFS"));
	// Weight progress across definition packs by their top-level .ocd entry count
	// (e.g. Objects.ocd gets ~44% instead of the same slice as a 1-def overload).
	struct WeightedDefRes
	{
		C4GameRes *res;
		int weight;
	};
	std::vector<WeightedDefRes> def_packs;
	int total_weight = 0;
	for (C4GameRes *def = Parameters.GameRes.iterRes(nullptr, NRT_Definitions); def; def = Parameters.GameRes.iterRes(def, NRT_Definitions))
	{
		int w = 1;
		C4Group probe;
		if (C4Application::Instance().Reloc.Open(probe, def->getFile()))
		{
			w = std::max<int>(1, static_cast<int>(probe.EntryCount(C4CFN_DefFiles)));
		}
		def_packs.push_back({def, w});
		total_weight += w;
	}
	int scen_weight = std::max<int>(1, static_cast<int>(ScenarioFile.EntryCount(C4CFN_DefFiles)));
	total_weight += scen_weight;

	constexpr float kDefsStart = 12.0f;
	constexpr float kDefsSpan = 46.0f; // 12% -> 58%
	int acc_weight = 0;
	// Load specified defs
	for (const auto &pack : def_packs)
	{
		float min_progress = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
		acc_weight += pack.weight;
		float max_progress = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
		def_count += Definitions.Load(pack.res->getFile(), C4D_Load_RX, C4Config::Active().General.LanguageEx.c_str(), &C4Application::Instance().SoundSystem, true, min_progress, max_progress);

		// Def load failure
		if (Definitions.LoadFailure)
		{
			return false;
		}
	}

	// Load for scenario file - ignore sys group here, because it has been loaded already
	float scen_min = kDefsStart + (kDefsSpan * static_cast<float>(acc_weight)) / static_cast<float>(total_weight);
	def_count += Definitions.Load(ScenarioFile, C4D_Load_RX, C4Config::Active().General.LanguageEx.c_str(), &C4Application::Instance().SoundSystem, true, true, scen_min, kDefsStart + kDefsSpan, false);

	// Absolutely no defs: we don't like that
	if (!def_count)
	{
		LogFatal(LoadResStr("IDS_PRC_NODEFS"));
		return false;
	}

	// Check def engine version (should be done immediately on def load)
	def_count = Definitions.CheckEngineVersion(C4XVER1, C4XVER2);
	if (def_count > 0)
	{
		LogF(LoadResStr("IDS_PRC_DEFSINVC4X"),def_count);
	}

	// Check for unmet requirements
	Definitions.CheckRequireDef();

	// build quick access table
	Definitions.BuildTable();

	// handle skeleton appends and includes
	Definitions.AppendAndIncludeSkeletons();

	// Done
	return true;
}


bool C4Game::OpenScenario()
{

	// Scenario from record stream
	if (!RecordStream.empty())
	{
		std::optional<std::string> RecordFile = C4Playback::StreamToRecord(RecordStream.c_str());
		if (!RecordFile)
		{
			LogFatal("[!] Could not process record stream data!");
			return false;
		}
		ScenarioFilename = std::move(*RecordFile);
	}

	// Scenario filename check & log
	if (ScenarioFilename.empty())
	{
		LogFatal(LoadResStr("IDS_PRC_NOC4S"));
		return false;
	}
	LogF(LoadResStr("IDS_PRC_LOADC4S"),ScenarioFilename.c_str());

	// get parent folder, if it's ocf
	pParentGroup = GroupSet.RegisterParentFolders(ScenarioFilename.c_str(), C4Application::Instance().Reloc);

	// open scenario
	if (pParentGroup)
	{
		// open from parent group
		if (!ScenarioFile.OpenAsChild(pParentGroup, GetFilename(ScenarioFilename.c_str())))
		{
			LogF("%s: %s", LoadResStr("IDS_PRC_FILENOTFOUND"), ScenarioFilename.c_str());
			return false;
		}
	}
	else
	{
		// open directly
		if (!C4Application::Instance().Reloc.Open(ScenarioFile, ScenarioFilename.c_str()))
		{
			LogF("%s: %s", LoadResStr("IDS_PRC_FILENOTFOUND"), ScenarioFilename.c_str());
			return false;
		}
	}

	// Remember full (absolute) path
	ScenarioFilename = ScenarioFile.GetFullName();

	// add scenario to group
	GroupSet.RegisterGroup(ScenarioFile, false, C4GSPrio_Scenario, C4GSCnt_Scenario);

	// Read scenario core
	if (!C4S.Load(ScenarioFile))
	{
		LogFatal(LoadResStr("IDS_PRC_FILEINVALID"));
		return false;
	}

	// Check minimum engine version
	if (CompareVersion(C4S.Head.C4XVer[0],C4S.Head.C4XVer[1]) > 0)
	{
		LogFatal(FormatString(LoadResStr("IDS_PRC_NOREQC4X"), C4S.Head.C4XVer[0],C4S.Head.C4XVer[1]).c_str());
		return false;
	}

	// Add scenario origin to group set
	if (!C4S.Head.Origin.empty() && !ItemIdentical(C4S.Head.Origin.c_str(), ScenarioFilename.c_str()))
	{
		GroupSet.RegisterParentFolders(C4S.Head.Origin.c_str(), C4Application::Instance().Reloc);
	}

	// Scenario definition preset
	std::optional<std::string> sDefinitionFilenames;
	if (!C4S.Definitions.AllowUserChange && (sDefinitionFilenames = C4S.Definitions.GetModules()))
	{
		DefinitionFilenames = std::move(*sDefinitionFilenames);
		if (!DefinitionFilenames.empty())
		{
			Log(LoadResStr("IDS_PRC_SCEOWNDEFS"));
		}
		else
		{
			Log(LoadResStr("IDS_PRC_LOCALONLY"));
		}
	}

	// Check mission access
#ifndef USE_CONSOLE
#ifndef _DEBUG
	if (C4S.Head.MissionAccess[0]
	 && !C4Application::Instance().isEditor
	 && !IsModule(C4Config::Active().General.MissionAccess, C4S.Head.MissionAccess.c_str()))
	{
		LogFatal(LoadResStr("IDS_PRC_NOMISSIONACCESS"));
		return false;
	}
#endif
#endif

	// Title
	C4Application::Instance().Languages.LoadComponentHost(&Title, ScenarioFile, C4CFN_Title, C4Config::Active().General.LanguageEx.c_str());
	if (std::optional<std::string> title = Title.GetLanguageString(C4Config::Active().General.LanguageEx.c_str()))
	{
		ScenarioTitle = std::move(*title);
	}
	else
	{
		ScenarioTitle = C4S.Head.Title;
	}

	// String tables
	C4Application::Instance().Languages.LoadComponentHost(&ScenarioLangStringTable, ScenarioFile, C4CFN_ScriptStringTbl, C4Config::Active().General.LanguageEx.c_str());

	// Custom scenario parameter definitions. Load even as network client to get localized option names
	ScenarioParameterDefs.Load(ScenarioFile, &ScenarioLangStringTable);

	// Load parameters (not as network client, because then team info has already been sent by host)
	if (!C4Application::Instance().Network.isEnabled() || C4Application::Instance().Network.isHost())
	{
		if (!Parameters.Load(ScenarioFile, &C4S, GameText.GetData(), &ScenarioLangStringTable, DefinitionFilenames.c_str(), &StartupScenarioParameters))
		{
			return false;
		}
	}

	SetInitProgress(4);

	// If scenario is a directory: Watch for changes
	if (!ScenarioFile.IsPacked() && pFileMonitor)
	{
		C4Game::Active().pFileMonitor->AddDirectory(ScenarioFile.GetFullName().c_str());
	}

	return true;
}

void C4Game::CloseScenario()
{
	// close scenario
	ScenarioFile.Close();
	GroupSet.CloseFolders();
	pParentGroup = nullptr;
	// remove if temporary
	if (!TempScenarioFile.empty())
	{
		EraseItem(TempScenarioFile.c_str());
		TempScenarioFile.clear();
	}
	// clear scenario section
	// this removes any temp files, which may yet need to be used by any future features
	// so better don't do this too early (like, in C4Game::Clear)
	ScenarioSections.clear();
	pCurrentScenarioSection = nullptr;
}


bool C4Game::PreInit()
{
	// init extra root group
	// this loads font definitions in this group as well
	// the function may return false, if no extra group is present - that is OK
	Extra.InitGroup(C4Application::Instance().Reloc);

	// Randomize
	RandomSeed = C4Application::Instance().HasFixedSeed ? C4Application::Instance().FixedSeed : time(nullptr);
	FixRandom(RandomSeed);

	// Timer flags
	GameGo = false;

	// init message input (default commands)
	MessageInput.Init();
	C4Game::Active().SetInitProgress(31.0f);

	// init keyboard input (default keys, plus overloads)
	if (!InitKeyboard())
	{
		LogFatal(LoadResStr("IDS_ERR_NOKEYBOARD"));
		return false;
	}

	// Load string table
	UpdateLanguage();

	// Player keyboard input: Key definitions and default sets
	if (!InitPlayerControlSettings())
	{
		return false;
	}
	C4Game::Active().SetInitProgress(32.0f);

	// Rank system
	DefaultRanks.Init(C4Config::Active().GetSubkeyPath("ClonkRanks"), LoadResStr("IDS_GAME_DEFRANKS"), 1000);
	C4Game::Active().SetInitProgress(33.0f);

	// Graphics system (required for GUI)
	if (!C4Application::Instance().GraphicsSystem.Init())
	{
		LogFatal(LoadResStr("IDS_ERR_NOGFXSYS"));
		return false;
	}

	// load GUI
#ifndef USE_CONSOLE
	C4Rect r;
	if (C4Application::Instance().isEditor)
	{
		C4Application::Instance().Console.GetSize(&r);
	}
	else
	{
		C4Application::Instance().FullScreen.GetSize(&r);
	}
	C4Application::Instance().pGUI->Init(0, 0, r.Wdt, r.Hgt, C4Application::Instance().GetUIScale());
#endif

	fPreinited = true;
	return true;
}

bool C4Game::Init()
{
	C4ValueNumbers numbers;
	IsRunning = false;

	InitProgress = 0;
	LastInitProgress = 0;
	PreLobbyInit = C4Startup::IsOpen();
	PreLobbyChangedLoader = false;
	SetInitProgress(0);

	// reinit keyboard to reflect any config changes that might have been done
	// this is a good time to do it, because no GUI dialogs are opened (when startup is deferred,
	// InitKeyboard() runs right after C4Startup::CloseStartup()).
	if (!C4Startup::IsOpen() && !InitKeyboard())
	{
		LogFatal(LoadResStr("IDS_ERR_NOKEYBOARD"));
	}

	// start log pos (used by startup)
	StartupLogPos = GetLogPos();
	fQuitWithError = false;
	LobbyUserAbort = false;

	// Store a start time that identifies this game on this host
	StartTime = time(nullptr);

	// Get PlayerFilenames from Config, if ParseCommandLine did not fill some in
	// Must be done here, because InitGame calls PlayerInfos.InitLocal
	if (PlayerFilenames.empty())
	{
		PlayerFilenames = C4Config::Active().General.Participants;
	}

	// Join a game?
	if (pJoinReference || !DirectJoinAddress.empty())
	{

		if (!C4Application::Instance().GraphicsSystem.pLoaderScreen)
		{
			// init extra; needed for loader screen
			Log(LoadResStr("IDS_PRC_INITEXTRA"));
			if (!Extra.Init())
			{
				LogFatal(LoadResStr("IDS_PRC_ERREXTRA"));
				return false;
			}

			// init loader
			if (!C4Application::Instance().isEditor && !C4Application::Instance().GraphicsSystem.InitLoaderScreen(C4S.Head.Loader.c_str()))
			{
				LogFatal(LoadResStr("IDS_PRC_ERRLOADER"));
				return false;
			}
		}

		SetInitProgress(5);

		// Initialize network
		if (pJoinReference)
		{
			// By reference
			bool success = InitNetworkFromReference(*pJoinReference);
			pJoinReference.reset();
			if (!success)
			{
				return false;
			}
		}
		else if (StartsWith(DirectJoinAddress, DirectJoinFilePrefix))
		{
			// By reference serialized to temp file
			if (!InitNetworkFromReferenceFile(DirectJoinAddress.c_str() + strlen(DirectJoinFilePrefix)))
			{
				return false;
			}
		}
		else
		{
			// By address
			if (!InitNetworkFromAddress(DirectJoinAddress.c_str()))
			{
				return false;
			}
		}

		// check wether console mode is allowed
		if (C4Application::Instance().isEditor && !Parameters.AllowDebug)
		{
			LogFatal(LoadResStr("IDS_TEXT_JOININCONSOLEMODENOTALLOW"));
			return false;
		}

		// do lobby (if desired)
		if (C4Application::Instance().Network.isLobbyActive())
		{
			if (!C4Application::Instance().Network.DoLobby())
			{
				return false;
			}
		}

		// Lobby finished (or runtime join into running game): now commit to loading the game
		PreLobbyInit = false;
		CloseStartupForGame();

		// get scenario
		std::string scenario_filename;
		SetInitProgress(6);
		if (!C4Application::Instance().Network.RetrieveScenario(&scenario_filename))
		{
			return false;
		}

		// open new scenario
		ScenarioFilename = scenario_filename;
		if (!OpenScenario())
		{
			return false;
		}
		TempScenarioFile = ScenarioFilename;

		// get everything else
		if (!Parameters.GameRes.RetrieveFiles())
		{
			return false;
		}

		// Check network game data scenario type (safety)
		if (!C4S.Head.NetworkGame)
		{
			LogFatal(LoadResStr("IDS_NET_NONETGAME"));
			return false;
		}

		SetInitProgress(7);

	}
	// Local game or host?
	else
	{
		// Open scenario
		if (!OpenScenario())
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}

		// init extra; needed for loader screen
		Log(LoadResStr("IDS_PRC_INITEXTRA"));
		if (!Extra.Init())
		{
			LogFatal(LoadResStr("IDS_PRC_ERREXTRA"));
			return false;
		}

		// init loader (deferred until lobby entry when launching from startup menu,
		// so the menu background doesn't swap behind pre-lobby dialogs like league signup)
		if (!PreLobbyInit && !C4Application::Instance().isEditor && !C4Application::Instance().GraphicsSystem.InitLoaderScreen(C4S.Head.Loader.c_str()))
		{
			LogFatal(LoadResStr("IDS_PRC_ERRLOADER"));
			return false;
		}

		// Init network
		if (!InitNetworkHost())
		{
			return false;
		}
		if (PreLobbyInit && !PreLobbyChangedLoader && !C4Application::Instance().isEditor)
		{
			if (!C4Application::Instance().GraphicsSystem.InitLoaderScreen(C4S.Head.Loader.c_str()))
			{
				LogFatal(LoadResStr("IDS_PRC_ERRLOADER"));
				return false;
			}
			PreLobbyChangedLoader = true;
		}
		PreLobbyInit = false;
		CloseStartupForGame();
		SetInitProgress(7);
	}

	// now free all startup gfx to make room for game gfx
	C4Startup::Unload();

	// Init debugmode
	DebugMode = !!C4Application::Instance().isEditor;
	if (C4Config::Active().General.AlwaysDebug)
	{
		DebugMode = true;
	}
	if (!Parameters.AllowDebug)
	{
		DebugMode = false;
	}

	// Init game
	if (!InitGame(ScenarioFile, IM_Normal, true, &numbers))
	{
		return false;
	}

	// Network final init
	if (C4Application::Instance().Network.isEnabled())
	{
		if (!C4Application::Instance().Network.FinalInit())
		{
			return false;
		}
	}
	// non-net may have to synchronize now to keep in sync with replays
	// also needs to synchronize to update transfer zones
	else
	{
		// - would kill DebugRec-sync for runtime debugrec starts
		C4DebugRecOff DBGRECOFF(!!C4S.Head.SaveGame);
		SyncClearance();
		Synchronize(false);
	}

	// Init players
	if (!InitPlayers(&numbers))
	{
		return false;
	}
	SetInitProgress(98);

	// Final init
	if (!InitGameFinal(IM_Normal))
	{
		return false;
	}
	SetInitProgress(99);

	// Sound modifier from savegames
	if (GlobalSoundModifier)
	{
		SetGlobalSoundModifier(GlobalSoundModifier._getPropList());
	}

	// Message board and upper board
	if (!C4Application::Instance().isEditor)
	{
		InitFullscreenComponents(true);
	}

	// Default fullscreen menu, in case any old surfaces are left (extra safety)
	C4Application::Instance().FullScreen.CloseMenu();

	// start statistics (always for now. Make this a config?)
	pNetworkStatistics = std::make_unique<C4Network2Stats>();

	// clear loader screen
	C4Application::Instance().GraphicsSystem.pLoaderScreen.reset();

	// game running now!
	IsRunning = true;

	// Start message
	Log(LoadResStr(C4S.Head.NetworkGame ? "IDS_PRC_JOIN" : C4S.Head.SaveGame ? "IDS_PRC_RESUME" : "IDS_PRC_START"));

	// set non-exclusive GUI
	C4Application::Instance().pGUI->SetExclusive(false);
	MultiMouse.PrepareStartup();

	// after GUI is made non-exclusive, recheck the scoreboard
	Scoreboard.DoDlgShow(0, false);
	SetInitProgress(100);

	// and redraw background
	C4Application::Instance().GraphicsSystem.InvalidateBg();

	// Notify editor
	C4Application::Instance().Console.InitGame();

	return true;
}

void C4Game::SetScenarioFilename(const char * scenario_filename)
{
	ScenarioFilename = scenario_filename;
	if (SEqualNoCase(GetFilename(scenario_filename), "scenario.txt"))
	{
		const char *name = GetFilename(scenario_filename);
		if (name != scenario_filename)
		{
			ScenarioFilename.resize(name - scenario_filename - 1);
		}
	}
}

void C4Game::Clear()
{
	pFileMonitor.reset();

	// fade out music
	C4Application::Instance().MusicSystem.FadeOut(2000);

	// game no longer running
	IsRunning = false;
	PointersDenumerated = false;

	C4ST_SHOWSTAT
	// C4ST_RESET

	// Evaluation
	if (GameOver)
	{
		if (!Evaluated)
		{
			Evaluate();
		}
	}

	// stop statistics
	pNetworkStatistics.reset();
	C4AulProfiler::Abort();

	// next mission (shoud have been transferred to C4Application now if next mission was desired)
	NextMission.clear();
	NextMissionText.clear();
	NextMissionDesc.clear();

	// Clear control
	MultiMouse.Clear();
	C4Application::Instance().Network.Clear();
	C4Application::Instance().Control.Clear();
	MouseControl.Clear();
	KeyboardInput.Clear();
	PlayerControlUserAssignmentSets.Clear();
	PlayerControlDefaultAssignmentSets.Clear();
	PlayerControlDefs.Clear();

	// Clear game info
	Scoreboard.Clear();
	Players.Clear();
	Parameters.Clear();
	RoundResults.Clear();
	C4S.Clear();
	ScenarioParameterDefs.Clear();
	StartupScenarioParameters.Clear();
	Info.Clear();
	Title.Clear();
	Names.Clear();
	GameText.Clear();
	RecordDumpFile.clear();
	RecordStream.clear();

#ifdef WITH_QT_EDITOR
	// clear console pointers held into script engine
	C4Application::Instance().Console.EditCursor.Clear();
	C4Application::Instance().Console.ClearGamePointers();
#endif
	// notify editor
	C4Application::Instance().Console.CloseGame();

	// Clear the particles before cleaning up the objects.
	Particles.Clear();
	// Clear the script GUI before cleaning up the objects.
	// This prevents unnecessary ClearPointers callbacks when deleting the objects.
	SavedScriptGuiValue.reset();
	ScriptGuiRoot.reset();

	DeleteObjects(true);

	// exit gui
	C4Application::Instance().pGUI->Clear();

	// Clear landscape
	Weather.Clear();
	Landscape.Clear();
	PXS.Clear();
	MaterialMap.Clear();
	TextureMap.Clear(); // texture map *MUST* be cleared after the materials, because of the patterns!
	PathFinder.Clear();
	TransferZones.Clear();

	Messages.Clear();
	MessageInput.Clear();
	SetGlobalSoundModifier(nullptr); // must be called before script engine clear
	C4Application::Instance().SoundSystem.Modifiers.Clear(); // free some prop list pointers

	// Clear script engine
	MapScript.Clear();
	Definitions.Clear();
	C4AulScriptEngine::Active().GameScript.Clear();
	C4PropListNumbered::ClearShelve(); // may be nonempty if there was a fatal error during section load
	C4AulScriptEngine::Active().Clear();
	pScenarioObjectsScript = nullptr;

	// delete any remaining prop lists and cyclic arrays from circular chains
	C4PropListNumbered::ClearNumberedPropLists(); 
	C4PropListScript::ClearScriptPropLists();
	C4PropListScript::CollectCycles();

	// Clear translation tables
	MainSysLangStringTable.Clear();
	ScenarioLangStringTable.Clear();

	// Cleanup remaining open scenario files
	CloseScenario();
	GroupSet.Clear();
	C4Application::Instance().MusicSystem.ClearGame();
	C4Application::Instance().SoundSystem.Clear(); // will be re-inited by application pre-init if running from startup system

	// Clear remaining graphics
#ifndef USE_CONSOLE
	C4Application::Instance().GraphicsResource.FontLoader.Clear();
	if (!C4Application::Instance().GraphicsSystem.ScriptShader.IsEmpty())
		C4Application::Instance().GraphicsSystem.MeshMaterialManager.ClearShaderCache();
#endif
	C4Application::Instance().GraphicsSystem.MeshMaterialManager.Clear();
	C4Application::Instance().GraphicsSystem.Clear();

	// global fullscreen class is not cleared, because it holds the carrier window
	// but the menu must be cleared (maybe move Fullscreen.Menu somewhere else?)
	C4Application::Instance().FullScreen.CloseMenu();

	// Message
	// avoid double message by not printing it if no restbl is loaded
	// this would log an "[Undefined]" only, anyway
	// (could abort the whole clear-procedure here, btw?)
	if (C4Application::Instance().Languages.HasStringTable())
	{
		Log(LoadResStr("IDS_CNS_GAMECLOSED"));
	}

	// clear game starting parameters
	DefinitionFilenames.clear();
	DirectJoinAddress.clear();
	ScenarioFilename.clear();
	PlayerFilenames.clear();

	// join reference
	pJoinReference.reset();

	// okay, game cleared now. Remember log section
	QuitLogPos = GetLogPos();

	fPreinited = false;
	PreLobbyInit = false;
	PreLobbyChangedLoader = false;
	C4PropListNumbered::ResetEnumerationIndex();

	// FIXME: remove this
	Default();
}

void C4Game::ClearPreLobbyInit()
{
	pFileMonitor.reset();
	C4Application::Instance().Network.Clear();
	C4Application::Instance().Control.Clear();
	Parameters.Clear();
	C4S.Clear();
	ScenarioParameterDefs.Clear();
	StartupScenarioParameters.Clear();
	Title.Clear();
	ScenarioLangStringTable.Clear();
	CloseScenario();
	GroupSet.Clear();

	DefinitionFilenames.clear();
	DirectJoinAddress.clear();
	ScenarioFilename.clear();
	ScenarioTitle.clear();
	PlayerFilenames.clear();
	pJoinReference.reset();
	fLobby = false;
	fObserve = false;
	NetworkActive = false;
	LobbyUserAbort = false;
	InitProgress = 0;
	LastInitProgress = 0;
	QuitLogPos = GetLogPos();

	if (PreLobbyChangedLoader)
	{
		C4Application::Instance().GraphicsSystem.InitLoaderScreen(C4CFN_StartupBackgroundMain);
		PreLobbyChangedLoader = false;
	}
	PreLobbyInit = false;
}

void C4Game::CloseStartupForGame()
{
	if (C4Startup::IsOpen())
	{
		C4Startup::CloseStartup();
		if (!InitKeyboard())
		{
			LogFatal(LoadResStr("IDS_ERR_NOKEYBOARD"));
		}
	}
}

bool C4Game::GameOverCheck()
{
	// Only every 35 ticks
	if (C4Game::Active().iTick35)
	{
		return false;
	}

	// do not GameOver in replay
	if (C4Application::Instance().Control.isReplay())
	{
		return false;
	}

	// All players eliminated: game over
	bool all_players_eliminated = false;
	if (!Players.GetCountNotEliminated())
	{
		all_players_eliminated = true;
	}

	// Message
	if (all_players_eliminated)
	{
		DoGameOver();
	}

	return GameOver;
}

C4ST_NEW(ControlRcvStat,    "C4Game::Execute ReceiveControl")
C4ST_NEW(ControlStat,       "C4Game::Execute ExecuteControl")
C4ST_NEW(ExecObjectsStat,   "C4Game::Execute ExecObjects")
C4ST_NEW(GEStats,           "C4Game::Execute pGlobalEffects->Execute")
C4ST_NEW(PXSStat,           "C4Game::Execute PXS.Execute")
C4ST_NEW(DynPartStat,       "C4Game::Execute Particles.Execute")
C4ST_NEW(MassMoverStat,     "C4Game::Execute MassMover.Execute")
C4ST_NEW(WeatherStat,       "C4Game::Execute Weather.Execute")
C4ST_NEW(PlayersStat,       "C4Game::Execute Players.Execute")
C4ST_NEW(LandscapeStat,     "C4Game::Execute Landscape.Execute")
C4ST_NEW(MusicSystemStat,   "C4Game::Execute MusicSystem.Execute")
C4ST_NEW(MessagesStat,      "C4Game::Execute Messages.Execute")

#define EXEC_S(Expressions, Stat) \
  { C4ST_START(Stat) Expressions C4ST_STOP(Stat) }

#define EXEC_S_DR(Expressions, Stat, DebugRecName) { if (C4Config::Active().General.DebugRec) AddDbgRec(RCT_Block, DebugRecName, 6); EXEC_S(Expressions, Stat) }
#define EXEC_DR(Expressions, DebugRecName) { if (C4Config::Active().General.DebugRec) AddDbgRec(RCT_Block, DebugRecName, 6); Expressions }

bool C4Game::Execute() // Returns true if the game is over
{
	// Let's go
	GameGo = true;

	// Network
	C4Application::Instance().Network.Execute();

	// Prepare control
	bool control_prepared;
	EXEC_S(     control_prepared = C4Application::Instance().Control.Prepare();     , ControlStat )
	if (!control_prepared)
	{
		return false; // not ready yet: wait
	}

	// Halt
	if (HaltCount || MultiMouse.PausesGame())
	{
		return false;
	}

	// Snapshot render-only previous tick positions before any simulation mutations this tick
	PrepareRenderInterpolation();

	if (C4Config::Active().General.DebugRec)
	{
		Landscape.DoRelights();
	}

	// Execute the control
	C4Application::Instance().Control.Execute();
	if (!IsRunning)
	{
		return false;
	}
	MultiMouse.TryStart();
	if (MultiMouse.PausesGame()) return false;

	// Ticks
	EXEC_DR(    Ticks();                                                , "Ticks")

	if (C4Config::Active().General.DebugRec)
	{
		// debugrec
		AddDbgRec(RCT_DbgFrame, &FrameCounter, sizeof(int32_t));
	}

	// allow the particle system to execute the next frame BEFORE the other game stuff is calculated since it will run in parallel to the main thread
	Particles.CalculateNextStep();

	// Game

	EXEC_S(     ExecObjects();                    , ExecObjectsStat )
	EXEC_S_DR(  C4Effect::Execute(&C4AulScriptEngine::Active().pGlobalEffects);
	            C4Effect::Execute(&C4AulScriptEngine::Active().GameScript.pScenarioEffects);
	                                              , GEStats             , "GEEx\0");
	EXEC_S_DR(  PXS.Execute();                    , PXSStat             , "PXSEx")
	EXEC_S_DR(  MassMover.Execute();              , MassMoverStat       , "MMvEx")
	EXEC_S_DR(  Weather.Execute();                , WeatherStat         , "WtrEx")
	EXEC_S_DR(  Landscape.Execute();              , LandscapeStat       , "LdsEx")
	EXEC_S_DR(  Players.Execute();                , PlayersStat         , "PlrEx")
	EXEC_S_DR(  Messages.Execute();             , MessagesStat        , "MsgEx")

	EXEC_DR(    if (MultiMouse.OwnsGameplay()) MultiMouse.Execute(); else MouseControl.Execute(); , "Input")

	EXEC_DR(    GameOverCheck();                                        , "Misc\0")

	C4Application::Instance().Control.DoSyncCheck();

	// Evaluation; Game over dlg
	if (GameOver)
	{
		if (!Evaluated)
		{
			Evaluate();
		}
		if (!GameOverDlgShown)
		{
			ShowGameOverDlg();
		}
	}

	// show stat each 1000 ticks
	if (!(FrameCounter % 1000))
	{
		C4ST_SHOWPARTSTAT(FrameCounter)
		C4ST_RESETPART
	}

	// Periodically reclaim unreachable circular references among script proplists and arrays
	if (!(FrameCounter % 1024))
	{
		C4PropListScript::CollectCycles();
	}

	if (C4Config::Active().General.DebugRec)
	{
		AddDbgRec(RCT_Block, "eGame", 6);
		Landscape.DoRelights();
	}

	return true;
}

void C4Game::InitFullscreenComponents(bool is_running)
{
	// It can happen that this is called before graphics are loaded due to
	// an early OnResolutionChanged() call. Ignore it, the message board,
	// upper board and viewports will be initialized within the regular
	// startup sequence then.
	if (!C4Application::Instance().GraphicsResource.IsInitialized())
	{
		return;
	}

	// fullscreen message board
	C4Facet cgo;
	cgo.Set(C4Application::Instance().FullScreen.pSurface.get(), 0, 0, C4GUI::GetScreenWdt(), C4GUI::GetScreenHgt());
	C4Application::Instance().GraphicsSystem.MessageBoard->Init(cgo, !is_running);
	if (is_running)
	{
		// running game: Message board upper board and viewports
		C4Facet cgo2;
		cgo2.Set(C4Application::Instance().FullScreen.pSurface.get(), 0, 0, C4GUI::GetScreenWdt(), C4UpperBoardHeight);
		C4Application::Instance().GraphicsSystem.UpperBoard.Init(cgo2);
		C4Application::Instance().Viewports.RecalculateViewports();
	}
}

bool C4Game::InitMaterialTexture()
{
	// Clear old data
	TextureMap.Clear();
	MaterialMap.Clear();

	// Check for scenario local materials
	bool has_local_materials = C4Game::Active().ScenarioFile.FindEntry(C4CFN_Material);

	// Load all materials
	C4GameRes *material_resource = nullptr;
	bool first = true;
	bool overload_materials = true;
	bool overload_textures = true;
	long tex_count = 0;
	long mat_count = 0;
	while (overload_materials || overload_textures)
	{

		// Are there any scenario local materials that need to be looked at firs?
		C4Group materials;
		if (has_local_materials)
		{
			if (!materials.OpenAsChild(&C4Game::Active().ScenarioFile, C4CFN_Material))
			{
				return false;
			}
			// Once only
			has_local_materials = false;
		}
		else
		{
			// Find next external material source
			material_resource = C4Game::Active().Parameters.GameRes.iterRes(material_resource, NRT_Material);
			if (!material_resource)
			{
				break;
			}
			if (!C4Application::Instance().Reloc.Open(materials, material_resource->getFile()))
			{
				return false;
			}
		}

		// Texture loader will access out of order. Pre-cache the small text-files to prevent rewind.
		materials.PreCacheEntries(C4CFN_TexMap);
		materials.PreCacheEntries(C4CFN_MaterialFiles, true);

		// First material file? Load texture map.
		bool continue_overload_materials = false;
		bool continue_overload_textures = false;
		if (first)
		{
			long tme_count = TextureMap.LoadMap(materials, C4CFN_TexMap, &continue_overload_materials, &continue_overload_textures);
			LogF(LoadResStr("IDS_PRC_TEXMAPENTRIES"), tme_count);
			// Only once
			first = false;
		}
		else
		{
			// Check overload-flags only
			if (!C4TextureMap::LoadFlags(materials, C4CFN_TexMap, &continue_overload_materials, &continue_overload_textures))
			{
				overload_materials = overload_textures = false;
			}
		}

		// Load textures
		if (overload_textures)
		{
			int local_text_count = TextureMap.LoadTextures(materials);
			// Automatically continue search if no texture was found
			if (!local_text_count)
			{
				continue_overload_textures = true;
			}
			tex_count += local_text_count;
		}

		// Load materials
		if (overload_materials)
		{
			int local_mat_count = MaterialMap.Load(materials);
			// Automatically continue search if no material was found
			if (!local_mat_count)
			{
				continue_overload_materials = true;
			}
			mat_count += local_mat_count;
		}

		// Set flags
		overload_textures = continue_overload_textures;
		overload_materials = continue_overload_materials;
	}

	// Logs
	LogF(LoadResStr("IDS_PRC_TEXTURES"), tex_count);
	LogF(LoadResStr("IDS_PRC_MATERIALS"), mat_count);

	// Load material enumeration
	if (!MaterialMap.LoadEnumeration(ScenarioFile))
	{
		LogFatal(LoadResStr("IDS_PRC_NOMATENUM"));
		return false;
	}

	// Initialize texture map
	TextureMap.Init();

	// Cross map mats (after texture init, because Material-Texture-combinations are used)
	if (!MaterialMap.CrossMapMaterials(C4S.Landscape.Material.c_str()))
	{
		return false;
	}

	// get material script funcs
	MaterialMap.UpdateScriptPointers();

	return true;
}

void C4Game::ClearObjectPtrs(C4Object *to_obj)
{
	// Without the mark, the only pointer from another object is in the contents of the container.
	if (!to_obj->PointedTo)
	{
		if (to_obj->Contained) to_obj->Contained->Contents.Remove(to_obj);
		to_obj->ClearPointers(to_obj);
#ifndef NDEBUG
		C4ObjectPtr::Unmarked = to_obj;
		for (const C4ObjectList *list : { static_cast<C4ObjectList *>(&Objects), &Objects.InactiveObjects })
		{
			for (C4Object *obj : *list)
			{
				if (obj == to_obj) continue;
				assert(!obj->Contents.GetLink(to_obj));
				obj->ClearPointers(to_obj);
			}
		}
		C4ObjectPtr::Unmarked = nullptr;
#endif
		return;
	}
	// May not call Objects.ClearPointers() because that would
	// remove pObj from primary list and pObj is to be kept
	// until CheckObjectRemoval().
	for (C4Object *obj : Objects)
	{
		obj->ClearPointers(to_obj);
	}
	// check in inactive objects as well
	for (C4Object *obj : Objects.InactiveObjects)
	{
		obj->ClearPointers(to_obj);
	}
}

void C4Game::ClearPointers(C4Object * obj)
{
	C4AulScriptEngine::Active().AulExec.ClearPointers(obj);
	Objects.ForeObjects.ClearPointers(obj);
	Messages.ClearPointers(obj);
	ClearObjectPtrs(obj);
	C4Application::Instance().SoundSystem.ClearPointers(obj);
	Players.ClearPointers(obj);
	C4Application::Instance().Viewports.ClearPointers(obj);
	MessageInput.ClearPointers(obj);
	C4Application::Instance().Console.ClearPointers(obj);
	MouseControl.ClearPointers(obj);
	MultiMouse.ClearPointers(obj);
	if (ScriptGuiRoot)
	{
		ScriptGuiRoot->ClearPointers(obj);
	}
	TransferZones.ClearPointers(obj);
	if (C4AulScriptEngine::Active().pGlobalEffects)
	{
		C4AulScriptEngine::Active().pGlobalEffects->ClearPointers(obj);
	}
	if (C4AulScriptEngine::Active().GameScript.pScenarioEffects)
	{
		C4AulScriptEngine::Active().GameScript.pScenarioEffects->ClearPointers(obj);
	}
	Landscape.ClearPointers(obj);
}

bool C4Game::TogglePause()
{
	// pause toggling disabled during round evaluation
	if (C4GameOverDlg::IsShown())
	{
		return false;
	}
	// otherwise, toggle
	if (IsPaused())
	{
		return Unpause();
	}
	else
	{
		return Pause();
	}
}

bool C4Game::Pause()
{
	// already paused?
	if (IsPaused())
	{
		return false;
	}
	// pause by net?
	if (C4Application::Instance().Network.isEnabled())
	{
		// league? Vote...
		if (Parameters.isLeague() && !C4Game::Active().Evaluated)
		{
			C4Application::Instance().Network.Vote(VT_Pause, true, true);
			return false;
		}
		// host only
		if (!C4Application::Instance().Network.isHost())
		{
			return true;
		}
		C4Application::Instance().Network.Pause();
	}
	else
	{
		// pause game directly
		C4Game::Active().HaltCount = true;
	}
	C4Application::Instance().Console.UpdateHaltCtrls(IsPaused());
	return true;
}

bool C4Game::Unpause()
{
	// already paused?
	if (!IsPaused())
	{
		return false;
	}
	// pause by net?
	if (C4Application::Instance().Network.isEnabled())
	{
		// league? Vote...
		if (Parameters.isLeague() && !C4Game::Active().Evaluated)
		{
			C4Application::Instance().Network.Vote(VT_Pause, true, false);
			return false;
		}
		// host only
		if (!C4Application::Instance().Network.isHost())
		{
			return true;
		}
		C4Application::Instance().Network.Start();
	}
	else
	{
		// unpause game directly
		C4Game::Active().HaltCount = false;
	}
	C4Application::Instance().Console.UpdateHaltCtrls(IsPaused());
	return true;
}

bool C4Game::IsPaused()
{
	// pause state defined either by network or by game halt count
	if (C4Application::Instance().Network.isEnabled())
	{
		return !C4Application::Instance().Network.isRunning();
	}
	return HaltCount || MultiMouse.PausesGame();
}

C4MouseControl *C4Game::GetPlayerMouseControl(int32_t player)
{
	if (MultiMouse.OwnsGameplay()) return MultiMouse.GetControl(player);
	if (MouseControl.IsActive() && MouseControl.GetPlayer() == player) return &MouseControl;
	return nullptr;
}

bool C4Game::HasSharedKeyboard() const
{
	int32_t keyboard_players = 0;
	for (auto *player = Players.First; player; player = player->Next)
		if (player->LocalControl && player->ControlSet && player->ControlSet->HasKeyboard()
		    && ++keyboard_players == 2)
			return true;
	return false;
}


C4Object* C4Game::NewObject( C4PropList *def, C4Object *creator,
                             int32_t owner, C4ObjectInfo *info,
                             int32_t x, int32_t y, int32_t r,
                             C4Real xdir, C4Real ydir, C4Real rdir,
                             int32_t con, int32_t controller, bool grow_from_center)
{
	// Safety
	if (!def)
	{
		return nullptr;
	}
	if (C4Config::Active().General.DebugRec)
	{
		C4RCCreateObj rect;
		memset(&rect, '\0', sizeof(rect));
		std::string_view(def->GetName()).copy(rect.id, sizeof(rect.id)); // binary record: keep the char array
		rect.oei = C4PropListNumbered::GetEnumerationIndex() + 1;
		rect.x = x;
		rect.y = y;
		rect.ownr = owner;
		AddDbgRec(RCT_CrObj, &rect, sizeof(rect));
	}

	// Create object
	C4Object *obj;
	if (!(obj = new C4Object))
	{
		return nullptr;
	}

	// Initialize object
	obj->Init( def, creator, owner, info, x, y, r, xdir, ydir, rdir, controller );

	// Add to object list
	if (!Objects.Add(obj))
	{
		delete obj;
		return nullptr;
	}

	// ---- From now on, object is ready to be used in scripts!
	// Construction callback
	C4AulParSet pars(creator);
	obj->Call(PSF_Construction, &pars);

	// AssignRemoval called? (Con 0)
	if (!obj->Status)
	{
		return nullptr;
	}
	// Do initial con (grow)
	obj->DoCon(con, grow_from_center);
	// AssignRemoval called? (Con 0)
	if (!obj->Status)
	{
		return nullptr;
	}
	// Success
	return obj;
}

void C4Game::DeleteObjects(bool delete_inactive)
{
	// del any objects
	Objects.DeleteObjects(delete_inactive);
	// reset resort flag
	fResortAnyObject = false;
}

C4Object* C4Game::CreateObject(C4ID id, C4Object *creator, int32_t owner,
                               int32_t x, int32_t y, int32_t r, bool grow_from_center,
                               C4Real xdir, C4Real ydir, C4Real rdir, int32_t controller)
{

	// Get pDef
	C4Def *def;
	if (!(def = C4Id2Def(id)))
	{
		return nullptr;
	}
	// Create object
	return NewObject(def, creator,
	                 owner, nullptr,
	                 x, y, r,
	                 xdir, ydir, rdir,
	                 FullCon, controller, grow_from_center);
}

C4Object* C4Game::CreateObject(C4PropList * proplist, C4Object *creator, int32_t owner,
                               int32_t x, int32_t y, int32_t r, bool grow_from_center, 
							   C4Real xdir, C4Real ydir, C4Real rdir, int32_t controller)
{
	// check Definition
	if (!proplist || !proplist->GetDef())
	{
		return nullptr;
	}
	// Create object
	return NewObject(proplist, creator,
	                 owner, nullptr,
	                 x, y,r,
	                 xdir, ydir, rdir,
					 FullCon, controller, grow_from_center);
}

C4Object* C4Game::CreateInfoObject(C4ObjectInfo *info, int32_t owner,
                                   int32_t x, int32_t y)
{
	C4Def *def;
	// Valid check
	if (!info)
	{
		return nullptr;
	}
	// Get def
	if (!(def = C4Id2Def(info->id)))
	{
		return nullptr;
	}
	// Create object
	return NewObject( def, nullptr,
	                  owner, info,
	                  x, y, 0,
	                  Fix0, Fix0, Fix0,
	                  FullCon, NO_OWNER, false);
}

C4Object* C4Game::CreateObjectConstruction(C4PropList * proplist,
    C4Object *creator,
    int32_t owner,
    int32_t center_x, int32_t bottom_y,
    int32_t con,
    bool adjust_terrain)
{
	// Get def
	if (!proplist)
	{
		return nullptr;
	}
	C4Def *def;
	if (!(def = proplist->GetDef()))
	{
		return nullptr;
	}

	int32_t wdt = def->Shape.Wdt;
	int32_t hgt = def->Shape.Hgt;
	int32_t x = center_x - wdt/2;
	int32_t y = bottom_y - hgt;

	// Terrain
	if (adjust_terrain)
	{
		// Clear site background (ignored for ultra-large structures)
		if (wdt * hgt < 12000)
		{
			Landscape.DigFreeRect(x, y, wdt, hgt);
		}
		// Raise Terrain
		Landscape.RaiseTerrain(x, y + hgt, wdt);
	}

	// Create object
	C4Object *obj;
	if (!(obj = NewObject(proplist, creator,
	                     owner, nullptr,
	                     center_x, bottom_y, 0,
	                     Fix0, Fix0, Fix0,
	                     con, creator ? creator->Controller : NO_OWNER, false)))
	{
		return nullptr;
	}

	return obj;
}

// Finds an object (OCF_Exclusive) that blocks a potential construction site in the given rectangle 
C4Object* C4Game::FindConstuctionSiteBlock(int32_t x, int32_t y, int32_t wdt, int32_t hgt)
{
	C4Rect search_area;
	search_area.x = x;
	search_area.y = y;
	search_area.Wdt = wdt;
	search_area.Hgt = hgt;

	C4LArea Area(&Objects.Sectors, x, y, wdt, hgt);
	C4LSector *sector;

	for (C4ObjectList *objects = Area.FirstObjectShapes(&sector); sector; objects = Area.NextObjectShapes(objects, &sector))
	{
		for (C4Object *obj : *objects)
		{
			if (obj->Status && !obj->Contained)
			{
				if (obj->OCF & OCF_Exclusive)
				{
					C4Rect blocking_area = obj->Shape;
					blocking_area.x += obj->GetX();
					blocking_area.y += obj->GetY();
					Landscape.Nearest(x + (wdt - blocking_area.Wdt) / 2, y + (hgt - blocking_area.Hgt) / 2,
					                  blocking_area.x, blocking_area.y);
					if (search_area.Overlap(blocking_area))
					{
						return obj;
					}
				}
			}
		}
	}
	return nullptr;
}

C4Object* C4Game::FindObject(C4Def * def,
                             int32_t x, int32_t y, int32_t wdt, int32_t hgt,
                             uint32_t ocf,
                             C4Object *find_next)
{

	C4Object *closest_obj = nullptr;
	int32_t closest_distance = 0;
	int32_t min_distance = -1;
	C4Object *find_next_copy = find_next;

	// check the easy case first: no instances at all?
	if (def && !def->Count)
	{
		return nullptr;
	}

	// Finding next closest: find closest but further away than last closest
	if (find_next && (wdt == -1) && (hgt == -1))
	{
		int32_t dx = Landscape.XAxis.Delta(x, find_next->GetX());
		int32_t dy = Landscape.YAxis.Delta(y, find_next->GetY());
		min_distance = dx * dx + dy * dy;
		find_next = nullptr;
	}

	// Scan all objects
	for (C4Object *obj : Objects)
	{
		// Not skipping to find next
		if (!find_next)
			// Status
			if (obj->Status)
				// ID
				if (!def || (obj->Def == def))
					// OCF (match any specified)
					if (obj->OCF & ocf)
						// Area
						{
							// Point
							if ((wdt == 0) && (hgt == 0))
							{
								if (Inside<int32_t>(Landscape.XAxis.Normalize(x - obj->GetX() - obj->Shape.x), 0, obj->Shape.Wdt-1))
									if (Inside<int32_t>(Landscape.YAxis.Normalize(y - obj->GetY() - obj->Shape.y), 0, obj->Shape.Hgt-1))
										return obj;
								continue;
							}
							// Closest
							if ((wdt == -1) && (hgt == -1))
							{
								int32_t dx = Landscape.XAxis.Delta(x, obj->GetX());
								int32_t dy = Landscape.YAxis.Delta(y, obj->GetY());
								int32_t distance = dx * dx + dy * dy;
								// same distance?
								if ((distance == min_distance) && !find_next_copy)
									return obj;
								// nearer than/first closest?
								if (!closest_obj || (distance < closest_distance))
									if (distance > min_distance)
									{
										closest_obj = obj;
										closest_distance = distance;
									}
							}
							// Range
							else if (Inside<int32_t>(Landscape.XAxis.Normalize(obj->GetX() - x), 0, wdt-1) && Inside<int32_t>(Landscape.YAxis.Normalize(obj->GetY() - y), 0, hgt-1))
								return obj;
						}

		// Find next mark reached
		if (obj == find_next_copy)
		{
			find_next = find_next_copy = nullptr;
		}
	}

	return closest_obj;

}

C4Object *C4Game::FindVisObject(float x, float y, int32_t player_nr, const C4Facet &viewport_game, const C4Facet &viewport_gui,
                                float game_x, float game_y, uint32_t category, float gui_x, float gui_y)
{
	// FIXME: Use C4FindObject here for optimization
	// -- can't really do that, since sectors ignore parallaxity, etc.
	// determine layer to search in
	C4Object *layer_object = nullptr;
	C4Player *player = Players.Get(player_nr);
	if (player && player->Cursor)
	{
		layer_object = player->Cursor->Layer;
	}
	// scan all object lists separately
	C4ObjectList *obj_list = &Objects.ForeObjects;
	while (obj_list)
	{
		// Scan all objects in list
		for (C4Object *obj : *obj_list)
		{
			// Status
			if (obj->Status == C4OS_NORMAL)
				// exclude fore-objects from main list
				if ((obj_list != &Objects) || (~obj->Category & C4D_Foreground))
					// exclude MouseIgnore-objects
					if (~obj->Category & C4D_MouseIgnore)
						// Category (match any specified)
						if (obj->Category & category)
							// Container
							if (!obj->Contained)
								// Visibility
								if (obj->IsVisible(player_nr, false))
									// Layer check: Layered objects are invisible to players whose cursor is in another layer
									// except for GUI: GUI always visible
								{
									if (obj->Layer != layer_object)
										if (obj_list != &Objects.ForeObjects)
											continue;
									// Area
									// get object position
									float obj_x, obj_y, check_x, check_y;
									if (obj_list == &Objects.ForeObjects)
									{
										// object position for HUD object
										check_x = gui_x; check_y = gui_y;
										obj->GetViewPos(obj_x, obj_y, -viewport_gui.X, -viewport_gui.Y, viewport_gui);
									}
									else
									{
										// object position for game object
										check_x = game_x; check_y = game_y;
										obj->GetViewPos(obj_x, obj_y, x, y, viewport_game);
										if (Landscape.XAxis.period) obj_x = check_x + Landscape.XAxis.DeltaF(check_x, obj_x);
										if (Landscape.YAxis.period) obj_y = check_y + Landscape.YAxis.DeltaF(check_y, obj_y);
									}
									// Point search
									if (Inside<float>(check_x-(obj_x+obj->Shape.x),0, float(obj->Shape.Wdt)-1))
										if (Inside<float>(check_y-(obj_y+obj->Shape.y-obj->addtop()),0, float(obj->Shape.Hgt+obj->addtop()-1)))
											return obj;
								}
		}
		// next list
		if (obj_list == &Objects.ForeObjects)
		{
			obj_list = &Objects;
		}
		else
		{
			obj_list = nullptr;
		}
	}

	// none found
	return nullptr;
}

int32_t C4Game::ObjectCount(C4ID id)
{
	C4Def *def;
	// check the easy cases first
	if (id != C4ID::None)
	{
		if (!(def = C4Id2Def(id)))
		{
			return 0; // no valid def
		}
		return def->Count;
	}
	int32_t count = 0;
	for (C4Object *obj : Objects)
	{
		// Status
		if (obj->Status)
		{
			++count;
		}
	}
	return count;
}

// Deletes removal-assigned data from list.
// Pointer clearance is done by AssignRemoval.

void C4Game::ObjectRemovalCheck() // Every ::Game.iTick255 by ExecObjects
{
	for (C4Object *obj : Objects)
	{
		if (!obj->Status && (obj->RemovalDelay == 0))
		{
			Objects.Remove(obj);
			delete obj;
		}
	}
}

void C4Game::PrepareRenderInterpolation()
{
	// Render-only snapshot; never affects simulation state, serialization, or network sync.
	for (C4Object *obj : Objects)
	{
		if (obj && obj->Status)
		{
			obj->SaveRenderInterpolationState();
		}
	}
	for (C4Player *plr = Players.First; plr; plr = plr->Next)
	{
		plr->SaveRenderInterpolationState();
	}
}

void C4Game::ExecObjects() // Every Tick1 by Execute
{
	if (C4Config::Active().General.DebugRec)
	{
		AddDbgRec(RCT_Block, "ObjEx", 6);
	}

	// Execute objects - reverse order to ensure
	for (C4Object *obj : Objects.reverse())
	{
		if (obj)
		{
			if (obj->Status)
			{
				// Execute object
				obj->Execute();
			}
			// Status reset: process removal delay
			else if (obj->RemovalDelay > 0)
			{
				obj->RemovalDelay--;
			}
		}
	}

	if (C4Config::Active().General.DebugRec)
	{
		AddDbgRec(RCT_Block, "ObjCC", 6);
	}

	// Cross check objects
	Objects.CrossCheck();

	if (C4Config::Active().General.DebugRec)
	{
		AddDbgRec(RCT_Block, "ObjRs", 6);
	}

	// Resort
	if (fResortAnyObject)
	{
		fResortAnyObject = false;
		Objects.ResortUnsorted();
	}

	if (C4Config::Active().General.DebugRec)
	{
		AddDbgRec(RCT_Block, "ObjRm", 6);
	}

	// Removal
	if (!C4Game::Active().iTick255)
	{
		ObjectRemovalCheck();
	}
}

C4ID DefFileGetID(const char *filename)
{
	C4Group group;
	if (!group.Open(filename))
	{
		return C4ID::None;
	}
	C4Def DefCore;
	if (!DefCore.LoadDefCore(group))
	{
		group.Close();
		return C4ID::None;
	}
	group.Close();
	return DefCore.id;
}

bool C4Game::DropFile(const char *filename, float x, float y)
{
	C4ID id;
	C4Def *def;
	// Drop def to create object
	if (SEqualNoCase(GetExtension(filename), "ocd"))
	{
		// Get id from file
		if ((id = DefFileGetID(filename)))
		{
			// Get loaded def or try to load def from file
			if ((def = C4Id2Def(id))
			 || (Definitions.Load(filename, C4D_Load_RX, C4Config::Active().General.LanguageEx.c_str(),&C4Application::Instance().SoundSystem) && (def = C4Id2Def(id))) )
			{
				return DropDef(id, x, y);
			}
		}
		// Failure
		C4Application::Instance().Console.Out(FormatString(LoadResStr("IDS_CNS_DROPNODEF"),GetFilename(filename)).c_str());
		return false;
	}
	return false;
}

bool C4Game::DropDef(C4ID id, float x, float y)
{
	// Get def
	C4Def *def;
	if ((def = C4Id2Def(id)))
	{
		C4Application::Instance().Control.DoInput(CID_EMMoveObj, C4ControlEMMoveObject::CreateObject(id, ftofix(x), ftofix(y), nullptr), CDT_Decide);
		return true;
	}
	else
	{
		// Failure
		C4Application::Instance().Console.Out(FormatString(LoadResStr("IDS_CNS_DROPNODEF"),id.ToString()).c_str());
	}
	return false;
}

void C4Game::CastObjects(C4ID id, C4Object *creator, int32_t amount, int32_t level, int32_t x, int32_t y, int32_t owner, int32_t controller, C4ValueArray *out_objects)
{
	int32_t out_obj_size = 0;
	if (out_objects)
	{
		out_obj_size = out_objects->GetSize();
		out_objects->SetSize(out_obj_size + amount);
	}
	for (int32_t count = 0; count < amount; count++)
	{
		// Must do these calculation steps separately, because the order of
		// invokations of Random() is not defined if they're used as parameters
		int32_t angle = Random(360);
		C4Real xdir = C4REAL10(Random(2*level+1)-level);
		C4Real ydir = C4REAL10(Random(2*level+1)-level);
		C4Real rdir = itofix(Random(3)+1);
		C4Object *obj = CreateObject(id, creator, owner,
		             x, y,angle,
					 false,
		             xdir,
		             ydir,
		             rdir, controller);
		if (obj && obj->Status && out_objects)
		{
			(*out_objects)[out_obj_size + count] = C4VObj(obj);
		}
	}
}

void C4GameSec1Timer::OnSec1Timer()
{
	// updates the game clock
	if (C4Game::Active().TimeGo)
	{
		C4Game::Active().Time++;
		C4Game::Active().TimeGo = false;
	}
	C4Game::Active().FPS = C4Game::Active().cFPS;
	C4Game::Active().cFPS = 0;
	C4Application::Instance().GraphicsSystem.OnSec1Timer();
}

void C4Game::Default()
{
	PointersDenumerated = false;
	IsRunning = false;
	FrameCounter = 0;
	GameOver = GameOverDlgShown = InitialPlayersJoined = false;
	ScenarioFilename.clear();
	PlayerFilenames.clear();
	DefinitionFilenames.clear();
	DirectJoinAddress.clear();
	pJoinReference = nullptr;
	StartupPlayerCount = 0;
	StartupTeamCount = 0;
	ScenarioTitle.clear();
	HaltCount = 0;
	fReferenceDefinitionOverride = false;
	Evaluated = false;
	EvaluateOnAbort = false;
	TimeGo = false;
	Time = 0;
	StartTime = 0;
	InitProgress = 0; LastInitProgress = 0;
	FPS = cFPS = 0;
	fScriptCreatedObjects = false;
	fLobby = fObserve = false;
	iLobbyTimeout = 0;
	iTick2 = iTick3 = iTick5 = iTick10 = iTick35 = iTick255 = iTick1000 = 0;
	FullSpeed = false;
	FrameSkip = 1; DoSkipFrame = false;
	Definitions.Default();
	MaterialMap.Default();
	Objects.Default();
	Players.Default();
	Weather.Default();
	Landscape.Default();
	DefaultRanks.Default();
	MassMover.Default();
	PXS.Default();
	C4Application::Instance().GraphicsSystem.Default();
	C4S.Default();
	Messages.Default();
	MessageInput.Default();
	MouseControl.Default();
	PathFinder.Default();
	TransferZones.Default();
	GroupSet.Default();
	pParentGroup = nullptr;
	ScenarioSections.clear();
	pCurrentScenarioSection = nullptr;
	CurrentScenarioSection.clear();
	fResortAnyObject = false;
	pNetworkStatistics.reset();
	C4Application::Instance().MusicSystem.ClearGame();
	DebugPort = 0;
	DebugPassword.clear();
	DebugHost.clear();
	DebugWait = false;
	assert(!ScriptGuiRoot);
	ScriptGuiRoot.reset();
}

void C4Game::Evaluate()
{

	// League game?
	bool is_league = C4Application::Instance().Network.isEnabled() && C4Application::Instance().Network.isHost() && Parameters.isLeague();

	// Stop record
	std::string RecordName;
	uint8_t RecordSHA[SHA_DIGEST_LENGTH];
	if (C4Application::Instance().Control.isRecord())
	{
		C4Application::Instance().Control.StopRecord(&RecordName, is_league ? RecordSHA : nullptr);
	}

	// Send league result
	if (is_league)
	{
		C4Application::Instance().Network.LeagueGameEvaluate(RecordName.c_str(), RecordSHA);
	}

	// Players
	// saving local players only, because remote players will probably not rejoin after evaluation anyway)
	Players.Evaluate();
	Players.Save(true);

	// Round results
	RoundResults.EvaluateGame();

	// Set game flag
	Log(LoadResStr("IDS_PRC_EVALUATED"));
	Evaluated = true;
}

// Replaces spaces by line separators so that lines get no longer than max_line
// characters where possible
static void WordWrap(std::string &text, char space, char separator, int32_t max_line)
{
	size_t last_space = std::string::npos;
	int32_t line_run = 0;
	for (size_t pos = 0; pos < text.size(); ++pos)
	{
		// Store last space
		if (text[pos] == space) last_space = pos;
		// Separator encountered: reset line run
		if (text[pos] == separator) line_run = 0;
		// Need a break, insert at last space
		if (line_run >= max_line && last_space != std::string::npos)
			{ text[last_space] = separator; line_run = pos - last_space; }
		// Line run
		line_run++;
	}
}

void C4Game::DrawCrewOverheadText(C4TargetFacet &cgo, int32_t player_nr, const C4ViewProjection *projection)
{
	// All drawing in this function must not be affected by zoom; but remember zoom and reset later.
	ZoomData r;
	C4Application::Instance().pDraw->GetZoom(&r);
	const float zoom = r.Zoom;
	r.Zoom = 1.0;
	C4Application::Instance().pDraw->SetZoom(r);
	// Text and cursor mark are scaled like the rest of the UI
	const float ui_zoom = C4Application::Instance().GetHUDScale();

	// Offset for all text/objects
	const float fixedOffsetX = -cgo.X * cgo.Zoom + cgo.X;
	const float fixedOffsetY = (-cgo.Y - 10.0f) * cgo.Zoom + cgo.Y;

	// Draw cursor mark arrow & cursor object name
	C4Facet &fctCursor = C4Application::Instance().GraphicsResource.fctMouseCursor;
	for (C4Player *player = Players.First; player; player = player->Next)
	{
		// Draw a small selector & name above the cursor? F.e. after switching crew.
		const bool drawCursorInfo = (player->Number == player_nr || player_nr == NO_OWNER) // only for the viewport's player..
			                     && (player->CursorFlash && player->Cursor); // ..and if the player wants to show their cursor.
		// Otherwise, for allied players we might want to draw player & crew names.
		// Note that these two conditions are generally mutually-exclusive.
		const bool drawPlayerAndCursorNames = (player->Number != player_nr) // Never for own player..
			                               && (C4Config::Active().Graphics.ShowCrewNames || C4Config::Active().Graphics.ShowCrewCNames) // ..and if the settings allow it..
			                               && !Hostile(player_nr, player->Number) && !player->IsInvisible(); // ..and of course only if applicable.
		
		if (!drawPlayerAndCursorNames && !drawCursorInfo)
		{
			continue;
		}

		// Lambda to calculate correct drawing position of object, (re-)adjusted by zoom.
		float drawX, drawY, drawZoom;
		auto calculateObjectTextPosition = [&](C4Object *obj)
		{
			if (projection)
			{
				projection->GameToWindow(obj->GetRenderX(), obj->GetRenderY(), drawX, drawY);
				drawX += cgo.X;
				drawY += cgo.Y - 10.0f * cgo.Zoom - obj->Def->Shape.Hgt * 0.5f;
				return;
			}
			obj->GetDrawPosition(cgo, obj->GetRenderX(), obj->GetRenderY(), 1.0, drawX, drawY, drawZoom);
			drawX = drawX * cgo.Zoom + fixedOffsetX;
			drawY = drawY * cgo.Zoom - static_cast<float>(obj->Def->Shape.Hgt) / 2.0 + fixedOffsetY;
		};

		// Actual text output!
		if (drawPlayerAndCursorNames)
		{
			// We need to show crew names for that player, we do so for every crew-member.
			for (C4Object * const & crew : player->Crew)
			{
				if (!crew->Status || !crew->Def) continue;
				if (crew->Contained) continue;
				if ((crew->OCF & OCF_CrewMember) == 0) continue;
				if (!crew->IsVisible(player_nr, false)) continue;

				calculateObjectTextPosition(crew);
				drawY -= 5.0f; // aesthetical offset

				// compose string
				std::string text;
				if (C4Config::Active().Graphics.ShowCrewNames)
				if (C4Config::Active().Graphics.ShowCrewCNames)
				{
					text = FormatString("%s (%s)", crew->GetName(), player->GetName());
				}
				else
				{
					text = player->GetName() ? player->GetName() : "";
				}
				else
				{
					text = crew->GetName() ? crew->GetName() : "";
				}

				// Word wrap to cgo width
				int32_t char_width, dummy;
				C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent("m", char_width, dummy, false);
				int32_t iMaxLine = std::max<int32_t>(cgo.Wdt / std::max<int32_t>(1, static_cast<int32_t>(char_width * ui_zoom)), 20);
				WordWrap(text, ' ', '|', iMaxLine);

				// Center text vertically, too
				int textWidth, textHeight;
				C4Application::Instance().GraphicsResource.FontRegular.GetTextExtent(text.c_str(), textWidth, textHeight, true);

				// Draw
				C4Application::Instance().pDraw->TextOut(text.c_str(), C4Application::Instance().GraphicsResource.FontRegular, ui_zoom, cgo.Surface, drawX, drawY - static_cast<float>(textHeight) * ui_zoom / 2.0, player->ColorDw | 0x7f000000, ACenter);
			}
		}
		else if (drawCursorInfo)
		{
			C4Object * const cursor = player->Cursor;
			calculateObjectTextPosition(cursor);

			// Draw a down-arrow above the Clonk's head
			const float cursor_wdt = fctCursor.Wdt * ui_zoom, cursor_hgt = fctCursor.Hgt * ui_zoom;
			drawY += -cursor_hgt;
			fctCursor.DrawX(cgo.Surface, drawX - cursor_wdt / 2.0, drawY, cursor_wdt, cursor_hgt, 4);
			// And possibly draw some info text, too
			if (cursor->Info)
			{
				int32_t texthgt = C4Application::Instance().GraphicsResource.FontRegular.GetLineHeight() * ui_zoom;
				std::string str;
				if (cursor->Info->Rank > 0)
				{
					str = FormatString("%s|%s", cursor->Info->sRankName.c_str(), cursor->GetName());
					texthgt += texthgt;
				}
				else
				{
					str = cursor->GetName() ? cursor->GetName() : "";
				}

				C4Application::Instance().pDraw->TextOut(str.c_str(), C4Application::Instance().GraphicsResource.FontRegular, ui_zoom, cgo.Surface,
					drawX,
					drawY - static_cast<float>(texthgt) / 2.0,
					0xffff0000, ACenter);
			}
		}
	}

	// Reset zoom
	r.Zoom = zoom;
	C4Application::Instance().pDraw->SetZoom(r);
}

void C4Game::Ticks()
{
	// Frames
	FrameCounter++; GameGo = FullSpeed;
	// Ticks
	if (++iTick2 == 2)       iTick2 = 0;
	if (++iTick3 == 3)       iTick3 = 0;
	if (++iTick5 == 5)       iTick5 = 0;
	if (++iTick10 == 10)     iTick10 = 0;
	if (++iTick35 == 35)     iTick35 = 0;
	if (++iTick255 == 255)   iTick255 = 0;
	if (++iTick1000 == 1000) iTick1000 = 0;

	// FPS / time
	cFPS++;
	TimeGo = true;

	// Frame skip
	if (FrameCounter % FrameSkip)
	{
		DoSkipFrame = true;
	}

	// Control
	C4Application::Instance().Control.Ticks();

	// Full speed
	if (GameGo)
	{
		C4Application::Instance().NextTick(); // short-circuit the timer
	}
	// statistics
	if (pNetworkStatistics)
	{
		pNetworkStatistics->ExecuteFrame();
	}
}

void C4Game::CompileFunc(StdCompiler *compiler, CompileSettings settings, C4ValueNumbers * numbers)
{
	if (settings.init_mode == IM_Normal && settings.fExact)
	{
		compiler->Name("Game");
		compiler->Value(mkNamingAdapt(Time,                  "Time",                  0));
		compiler->Value(mkNamingAdapt(FrameCounter,          "Frame",                 0));
		if (settings.fSync)
		{
			compiler->Value(mkNamingAdapt(C4Application::Instance().Control.ControlTick,   "ControlTick",           0));
			compiler->Value(mkNamingAdapt(C4Application::Instance().Control.SyncRate,      "SyncRate",              C4SyncCheckRate));
		}
		compiler->Value(mkNamingAdapt(iTick2,                "Tick2",                 0));
		compiler->Value(mkNamingAdapt(iTick3,                "Tick3",                 0));
		compiler->Value(mkNamingAdapt(iTick5,                "Tick5",                 0));
		compiler->Value(mkNamingAdapt(iTick10,               "Tick10",                0));
		compiler->Value(mkNamingAdapt(iTick35,               "Tick35",                0));
		compiler->Value(mkNamingAdapt(iTick255,              "Tick255",               0));
		compiler->Value(mkNamingAdapt(iTick1000,             "Tick1000",              0));
		compiler->Value(mkNamingAdapt(InitialPlayersJoined,  "InitialPlayersJoined", false));
		compiler->Value(mkNamingAdapt(StartupPlayerCount,    "StartupPlayerCount",    0));
		compiler->Value(mkNamingAdapt(StartupTeamCount,      "StartupTeamCount",      0));
		compiler->Value(mkNamingAdapt(C4PropListNumbered::EnumerationIndex,"ObjectEnumerationIndex",0));
		compiler->Value(mkNamingAdapt(mkParAdapt(CurrentScenarioSection, StdCompiler::RCT_All), "CurrentScenarioSection", ""));
		compiler->Value(mkNamingAdapt(fResortAnyObject,      "ResortAnyObj",          false));
		compiler->Value(mkNamingAdapt(mkParAdapt(GlobalSoundModifier, numbers),   "GlobalSoundModifier", C4Value()));
		compiler->Value(mkNamingAdapt(NextMission,           "NextMission",           std::string()));
		compiler->Value(mkNamingAdapt(NextMissionText,       "NextMissionText",       std::string()));
		compiler->Value(mkNamingAdapt(NextMissionDesc,       "NextMissionDesc",       std::string()));
		compiler->NameEnd();

		// Music settings
		compiler->Value(mkNamingAdapt(C4Application::Instance().MusicSystem, "Music"));

		// scoreboard compiles into main level [Scoreboard]
		compiler->Value(mkNamingAdapt(Scoreboard, "Scoreboard"));
		// Keyboard status of global keys synchronized for exact (runtime join) only; not for savegames,
		// as keys might be released between a savegame save and its resume
	}

	if (settings.fExact)
	{
		compiler->Value(mkNamingAdapt(Weather, "Weather"));
		compiler->Value(mkNamingAdapt(Landscape, "Landscape"));
		compiler->Value(mkNamingAdapt(Landscape.GetSky(), "Sky"));

		// save custom GUIs only if a real savegame and not for editor-scenario-saves or section changes
		if (settings.init_mode == IM_Normal)
		{
			compiler->Name("GUI");
			if (compiler->isDeserializer())
			{
				C4Value val;
				compiler->Value(mkNamingAdapt(mkParAdapt(val, numbers), "ScriptGUIs", C4VNull));
				// if loading, assume
				assert(ScriptGuiRoot->GetID() == 0); // ID of 0 means "had no subwindows ever" aka "is fresh" for root
				// we will need to denumerate and create the actual GUI post-loading
				// for now, just remember our enumerated ID
				if (val.GetType() == C4V_Enum)
				{
					int enumID = val._getInt();
					ScriptGuiRoot->SetEnumeratedID(enumID);
				}
			}
			else
			{
				// numbers keeps a pointer to the value until the savegame is written
				SavedScriptGuiValue = std::make_unique<C4Value>(ScriptGuiRoot->ToC4Value());
				compiler->Value(mkNamingAdapt(mkParAdapt(*SavedScriptGuiValue, numbers), "ScriptGUIs", C4VNull));
			}
			compiler->NameEnd();
		}
	}

	if (settings.fPlayers)
	{
		assert(compiler->isSerializer());
		// player parsing: Parse all players
		// This doesn't create any players, but just parses existing by their ID
		// Primary player ininitialization (also setting ID) is done by player info list
		// Won't work this way for binary mode!
		for (C4Player *pPlr = Players.First; pPlr; pPlr = pPlr->Next)
		{
			compiler->Value(mkNamingAdapt(mkParAdapt(*pPlr, numbers), FormatString("Player%d", pPlr->ID).c_str()));
		}
	}

	// Section load: Clear existing prop list numbering to make room for the new objects
	// Numbers will be re-acquired in C4GameObjects::PostLoad
	if (settings.init_mode == IM_Section)
	{
		C4PropListNumbered::ShelveNumberedPropLists();
	}

	compiler->Value(mkParAdapt(Objects, !settings.fExact, numbers));

	compiler->Value(mkNamingAdapt(mkParAdapt(C4AulScriptEngine::Active(), settings.init_mode == IM_Section, numbers), "Script"));
}

bool C4Game::CompileRuntimeData(C4Group &group, InitMode init_mode, bool exact, bool sync, C4ValueNumbers * numbers)
{
	Objects.Clear(init_mode != IM_Section);
	GameText.Load(group, C4CFN_Game);
	CompileSettings Settings(init_mode, false, exact, sync);
	// C4Game is not defaulted on compilation.
	// Loading of runtime data overrides only certain values.
	// Doesn't compile players; those will be done later
	if (GameText.GetData())
	{
		if (!CompileFromBuf_LogWarn<StdCompilerINIRead>(
		    mkParAdapt(*this, Settings, numbers),
		    GameText.GetDataBuf(), C4CFN_Game))
		{
			return false;
		}
		// Objects
		int32_t object_count = Objects.ObjectCount();
		if (object_count)
		{
			LogF(LoadResStr("IDS_PRC_OBJECTSLOADED"), object_count);
		}
	}
	// Success
	return true;
}

bool C4Game::SaveData(C4Group &group, bool save_section, bool save_exact, bool save_sync, C4ValueNumbers * numbers)
{
	if (save_exact)
	{
		std::string Buf;
		// Decompile (without players for scenario sections)
		DecompileToBuf_Log<StdCompilerINIWrite>(mkParAdapt(*this, CompileSettings(save_section ? IM_Section : IM_Normal, !save_section && save_exact, save_exact, save_sync), numbers), &Buf, "Game");

		// Empty? All default save a Game.txt anyway because it is used to signal the engine to not load Objects.c
		if (Buf.empty())
		{
			Buf = " ";
		}

		// Save
		return group.Add(C4CFN_Game, Buf, false, true);
	}
	else
	{
		// Clear any exact game data in case scenario is saved from savegame resume
		group.Delete(C4CFN_Game);

		// Save objects to file using system scripts
		int32_t objects_file_handle = C4AulScriptEngine::Active().CreateUserFile();
		C4AulParSet pars(objects_file_handle);
		C4Value result_c4v(C4AulScriptEngine::Active().GetPropList()->Call(PSF_SaveScenarioObjects, &pars));
		bool result = !!result_c4v;
		if (result_c4v.GetType() == C4V_Nil)
		{
			// Function returned nil: This usually means there was a script error during object writing.
			// It could also mean the scripter overloaded global func SaveScenarioObjects and returned nil.
			// In either case, objects will not match landscape any more, so better fail and don't save at all.
			LogF("ERROR: No valid result from global func " PSF_SaveScenarioObjects ". Saving objects failed.");
		}
		else
		{
			// Function completed successfully (returning true or false)
			C4AulUserFile *file = C4AulScriptEngine::Active().GetUserFile(objects_file_handle);
			if (!result || !file || !file->GetFileLength())
			{
				// Nothing written? Then we don't have objects.
				group.Delete(C4CFN_ScenarioObjectsScript);
				// That's OK; not an error.
				result = true;
			}
			else
			{
				// Write objects script to file!
				std::string data = file->GrabFileContents();
				result = group.Add(C4CFN_ScenarioObjectsScript, data, false, true);
			}
		}
		C4AulScriptEngine::Active().CloseUserFile(objects_file_handle);
		return result;
	}
}

bool C4Game::SaveGameTitle(C4Group &group)
{
	// Game not running
	if (!FrameCounter)
	{
		StdBuf bytes;
		size_t size;
		std::string real_filename;

		if (ScenarioFile.FindEntry(FormatString("%s.*",C4CFN_ScenarioTitle).c_str(), &real_filename, &size))
		{
			if (ScenarioFile.LoadEntry(real_filename.c_str(), &bytes))
			{
				group.Add(real_filename.c_str(), bytes, false, true);
			}
		}
	}
	// Fullscreen screenshot
	else if (!C4Application::Instance().isEditor && C4Application::Instance().Active)
	{
		int32_t iSfcWdt = 200;
		int32_t iSfcHgt = 150;
		auto sfcPic = std::make_unique<C4Surface>(iSfcWdt, iSfcHgt, 0);

		// Fullscreen
		C4Application::Instance().pDraw->Blit(C4Application::Instance().FullScreen.pSurface.get(),
		                        0.0f, 0.0f, float(C4GUI::GetScreenPixelWdt()),float(C4GUI::GetScreenPixelHgt())-C4Application::Instance().GraphicsResource.FontRegular.GetLineHeight()*C4GUI::GetZoom(),
		                        sfcPic.get(), 0,0, iSfcWdt, iSfcHgt);

		bool fOkay = true;
		fOkay = sfcPic->SavePNG(C4Config::Active().AtTempPath(C4CFN_TempTitle), false, false, false);

		std::string destFilename = FormatString("%s.png",C4CFN_ScenarioTitle);
		if (!fOkay)
		{
			return false;
		}
		if (!group.Move(C4Config::Active().AtTempPath(C4CFN_TempTitle),destFilename.c_str()))
		{
			return false;
		}
	}

	return true;
}

bool C4Game::DoKeyboardInput(C4KeyCode vk_code, C4KeyEventType event_type, bool alt, bool ctrl, bool shift, bool repeated, class C4GUI::Dialog *for_dialog, bool fPlrCtrlOnly, int32_t strength)
{
	// compose key
	C4KeyCodeEx Key(vk_code, C4KeyShiftState(alt*KEYS_Alt + ctrl*KEYS_Control + shift*KEYS_Shift), repeated);
	return DoKeyboardInput(Key, event_type, for_dialog, fPlrCtrlOnly, strength);
}


bool C4Game::DoKeyboardInput(C4KeyCodeEx key, C4KeyEventType event_type, class C4GUI::Dialog *for_dialog, bool fPlrCtrlOnly, int32_t strength)
{
	key.FixShiftKeys();
	// compose keyboard scope
	uint32_t InScope = 0;
	if (fPlrCtrlOnly)
	{
		InScope = KEYSCOPE_Control;
	}
	else
	{
		if (IsRunning)
		{
			InScope = KEYSCOPE_Generic;
		}
		// if GUI has keyfocus, this overrides regular controls
		if (C4Application::Instance().pGUI->HasKeyboardFocus() || for_dialog)
		{
			InScope |= KEYSCOPE_Gui;
			// control to console mode dialog: Make current keyboard target the active dlg,
			//  so it can process input
			if (for_dialog)
			{
				C4Application::Instance().pGUI->ActivateDialog(for_dialog);
			}
			// any keystroke in GUI resets tooltip times
			C4Application::Instance().pGUI->KeyAny();
		}
		else
		{
			if (!C4Application::Instance().isEditor)
			{
				if (C4Application::Instance().FullScreen.MainMenu && C4Application::Instance().FullScreen.MainMenu->IsActive()) // fullscreen menu
				{
					InScope |= KEYSCOPE_FullSMenu;
				}
				else if (C4Game::Active().C4S.Head.Replay && C4S.Head.Film) // film view only
				{
					InScope |= KEYSCOPE_FilmView;
				}
				else if (C4Application::Instance().Viewports.GetViewport(NO_OWNER)) // NO_OWNER-viewport-controls
				{
					InScope |= KEYSCOPE_FreeView;
				}
				else
				{
					// regular player viewport controls
					InScope |= KEYSCOPE_FullSView;
					// Keep gamepad players in control while a network round is running.
					if (!C4GameOverDlg::IsShown() && (!MultiMouse.IsSelecting()
					    || (Key_IsGamepad(key.Key) && !MultiMouse.PausesGame())))
					{
						InScope |= KEYSCOPE_Control;
					}
				}
			}
			else
			{
				// regular player viewport controls
				InScope |= KEYSCOPE_Control;
			}
		}
		// fullscreen/console (in running game)
		if (IsRunning)
		{
			if (C4Application::Instance().FullScreen.Active) InScope |= KEYSCOPE_Fullscreen;
			if (C4Application::Instance().Console.Active)    InScope |= KEYSCOPE_Console;
		}
	}
	// okay; do input
	if (KeyboardInput.DoInput(key, event_type, InScope, strength))
	{
		return true;
	}

	// A player holding their pickup key (Shift on the WASD layout) also
	// changes the modifier reported for the other player's physical keys.
	// Prefer explicitly shifted bindings, then try plain gameplay keys.
	if (key.dwShift == KEYS_Shift && (InScope & KEYSCOPE_Control) && HasSharedKeyboard())
	{
		key.dwShift = KEYS_None;
		return KeyboardInput.DoInput(key, event_type, KEYSCOPE_Control, strength);
	}

	// unprocessed key
	return false;
}

bool C4Game::CanQuickSave()
{
	// Network hosts only
	if (C4Application::Instance().Network.isEnabled() && !C4Application::Instance().Network.isHost())
	{
		Log(LoadResStr("IDS_GAME_NOCLIENTSAVE"));
		return false;
	}

	return true;
}

bool C4Game::QuickSave(const char *filename, const char *title, bool force_save)
{
	// Check
	if (!force_save)
	{
		if (!CanQuickSave())
		{
			return false;
		}
	}

	// Create savegame folder
	if (!C4Config::Active().General.CreateSaveFolder(C4Config::Active().AtUserDataPath(C4CFN_Savegames), LoadResStr("IDS_GAME_SAVEGAMESTITLE")))
	{
		Log(LoadResStr("IDS_GAME_FAILSAVEGAME"));
		return false;
	}

	// Create savegame subfolder(s)
	std::string save_folder;
	for (uint32_t i = 0; i < SCharCount(DirectorySeparator, filename); i++)
	{
		save_folder = C4Config::Active().AtUserDataPath(C4CFN_Savegames);
		AppendBackslash(save_folder);
		// Append filename up to the (i+1)-th directory separator
		const char *folder_end = filename;
		for (uint32_t j = 0; j <= i; j++)
		{
			folder_end = std::strchr(folder_end, DirectorySeparator) + (j < i ? 1 : 0);
		}
		save_folder.append(filename, folder_end - filename);
		if (!C4Config::Active().General.CreateSaveFolder(save_folder.c_str(), title))
		{
			Log(LoadResStr("IDS_GAME_FAILSAVEGAME"));
			return false;
		}
	}

	// Compose savegame filename
	std::string save_path = FormatString("%s%c%s", C4Config::Active().AtUserDataPath(C4CFN_Savegames), DirectorySeparator, filename);

	// Must not be the scenario file that is currently open
	if (ItemIdentical(ScenarioFilename.c_str(), save_path.c_str()))
	{
		StartSoundEffect("UI::Error");
		C4Application::Instance().GraphicsSystem.FlashMessage(LoadResStr("IDS_GAME_NOSAVEONCURR"));
		Log(LoadResStr("IDS_GAME_FAILSAVEGAME"));
		return false;
	}

	// Wait message
	Log(LoadResStr("IDS_HOLD_SAVINGGAME"));
	C4Application::Instance().GraphicsSystem.MessageBoard->EnsureLastMessage();

	// Save to target scenario file
	C4GameSaveSavegame game_save;
	if (!game_save.Save(save_path.c_str()))
	{
		Log(LoadResStr("IDS_GAME_FAILSAVEGAME"));
		return false;
	}

	// Success
	Log(LoadResStr("IDS_CNS_GAMESAVED"));
#ifdef OC_PLATFORM_WEB
	EM_ASM({ if (Module.onOpenClonkFilesChanged) Module.onOpenClonkFilesChanged(); });
#endif
	return true;
}

static void FileMonitorCallback(const char * file, const char * extrafile)
{
	C4Game::Active().ReloadFile(file);
}

bool C4Game::ReloadFile(const char *filepath)
{
	// not in network
	if (C4Application::Instance().Network.isEnabled())
	{
		return false;
	}
	C4PackCache::InvalidatePath(filepath);
	const char *relative_path = C4Config::Active().AtRelativePath(filepath);
	C4PackCache::InvalidatePath(relative_path);

	// a definition? or part of a definition?
	C4Def *def;
	if ((def = Definitions.GetByPath(relative_path)))
	{
		return ReloadDef(def->id);
	}
	// script?
	if (C4AulScriptEngine::Active().ReloadScript(relative_path, C4Config::Active().General.LanguageEx.c_str()))
	{
		ReLinkScriptEngine();
	}
	return true;
}

bool C4Game::ReloadDef(C4ID id)
{
	// not in network
	if (C4Application::Instance().Network.isEnabled())
	{
		return false;
	}

	// syncronize (close menus with dead surfaces, etc.)
	// no need to sync back player files, though
	Synchronize(false);

	// SolidMasks might be updated
	C4SolidMask::RemoveSolidMasks();

	// reload def
	C4Def *def = Definitions.ID2Def(id);
	if (!def)
	{
		return false;
	}

	// Open Graphics.ocg -- we might need to fetch some shader (slices)
	// from there when reloading mesh materials.
	if (!C4Application::Instance().GraphicsResource.RegisterGlobalGraphics()) return false;
	if (!C4Application::Instance().GraphicsResource.RegisterMainGroups()) return false;

	// Message
	LogF("Reloading %s from %s", def->id.ToString(), GetFilename(def->Filename.c_str()));

	// Ensure pack cache does not serve stale files for this definition
	C4PackCache::InvalidatePath(def->Filename.c_str());
	{
		C4Group probe;
		if (C4Application::Instance().Reloc.Open(probe, def->Filename.c_str()))
			C4PackCache::InvalidatePath(probe.GetFullName().c_str());
	}

	// Reload def
	bool reload_succeeded;
	if (Definitions.Reload(def, C4D_Load_RX, C4Config::Active().General.LanguageEx.c_str(), &C4Application::Instance().SoundSystem))
	{
		// update script engine - this will also do include callbacks and Freeze() def
		ReLinkScriptEngine();
		// Success, update all concerned object faces
		// may have been done by graphics-update already - but not for objects using graphics of another def
		// better update everything :)
		for (C4Object *obj : Objects)
		{
			if (obj->id == id)
			{
				obj->UpdateFace(true);
			}
		}
		reload_succeeded = true;
	}
	else
	{
		// Failure, remove all objects of this type
		for (C4Object *obj : Objects)
		{
			if (obj->id == id)
			{
				obj->AssignRemoval();
			}
		}
		// safety: If a removed def is being profiled, profiling must stop
		C4AulProfiler::Abort();
		// Kill def
		Objects.RemoveDefinition(def);
		Definitions.Remove(def);
		// Log
		Log("Reloading failure. All objects of this type removed.");
		reload_succeeded = false;
	}

	// close Graphics.ocg again
	C4Application::Instance().GraphicsResource.CloseFiles();
	// update game messages
	Messages.UpdateDef(id);
	// re-put removed SolidMasks
	C4SolidMask::PutSolidMasks();
	// done
	return reload_succeeded;
}

bool C4Game::ReloadParticle(const char *name)
{
	// not in network
	if (C4Application::Instance().Network.isEnabled())
	{
		return false;
	}
	// safety
	if (!name)
	{
		return false;
	}
	// get particle def
	C4ParticleDef *def = Particles.definitions.GetDef(name);
	if (!def)
	{
		return false;
	}
	// verbose
	LogF("Reloading particle %s from %s", def->Name.c_str(), GetFilename(def->Filename.c_str()));
	// Ensure pack cache does not serve stale files for this particle
	C4PackCache::InvalidatePath(def->Filename.c_str());
	{
		C4Group probe;
		if (C4Application::Instance().Reloc.Open(probe, def->Filename.c_str()))
			C4PackCache::InvalidatePath(probe.GetFullName().c_str());
	}
	// reload it
	if (!def->Reload())
	{
		// safer: remove all particles
		Particles.ClearAllParticles();
		delete def;
		LogF("Reloading failure. All particles removed.");
		// failure
		return false;
	}
	// success
	return true;
}

bool C4Game::InitGame(C4Group &group, InitMode init_mode, bool load_sky, C4ValueNumbers * numbers)
{
	// Activate debugger if requested
	// needs to happen before any scripts are compiled to bytecode so AB_DEBUG chunks will be inserted
	if (DebugPort)
	{
		if (Parameters.isLeague())
		{
			Log("Debugger disabled. Not allowed in league.");
		}
		else if (!::C4AulDebug::InitDebug(DebugPassword.c_str(), DebugHost.c_str()))
		{
			return false;
		}
	}

	struct PrewarmPauseGuard
	{
		bool active{false};
		bool keep_paused{false};
		explicit PrewarmPauseGuard(bool pause) : active(pause)
		{
			if (active)
			{
				C4PackCache::SetPaused(true);
				C4MaterialTextureCache::SetPaused(true);
			}
		}
		~PrewarmPauseGuard()
		{
			if (active && !keep_paused)
			{
				C4PackCache::SetPaused(false);
				C4MaterialTextureCache::SetPaused(false);
			}
		}
	} prewarm_pause_guard(init_mode == IM_Normal);

	if (init_mode == IM_Normal)
	{
		// Disable immutable pack & material texture caches in editor mode (where live file reload runs).
		// Any still-running menu pre-warmers stay paused throughout InitGame and gameplay,
		// and resume automatically on return to the menu in C4Startup::DoStartup().
		const bool allow_immutable_cache = !C4Application::Instance().isEditor;
		C4MaterialTextureCache::SetEnabled(allow_immutable_cache);
		if (!allow_immutable_cache)
			C4PackCache::SetEnabled(false);

		// Start background PNG/JPEG pre-decoding for landscape materials early so worker threads
		// decode Material.ocg concurrently with script init, def loading, and script linking.
		// (Def bitmaps and mesh textures are now lazy-loaded on demand, so Objects.ocd needs no eager scan.)
		std::unique_ptr<C4ImagePreloader> image_preloader;
		if (C4ImagePreloader::CanPreload())
		{
			image_preloader = std::make_unique<C4ImagePreloader>();
			for (C4GameRes *mat = Parameters.GameRes.iterRes(nullptr, NRT_Material); mat; mat = Parameters.GameRes.iterRes(mat, NRT_Material))
			{
				C4Group probe;
				if (C4Application::Instance().Reloc.Open(probe, mat->getFile()) && !probe.IsPacked())
				{
					if (!C4MaterialTextureCache::HasPrewarmedDir(probe.GetFullName().c_str()))
						image_preloader->EnqueueDirectoryTreeAsync(probe.GetFullName().c_str());
				}
			}
		}

		// file monitor
		if (C4Config::Active().Developer.AutoFileReload && C4Application::Instance().isEditor && !pFileMonitor)
		{
			pFileMonitor = std::make_unique<C4FileMonitor>(FileMonitorCallback);
		}

		// Defer C4Script AST parsing until all system, definition, and scenario scripts are loaded
		// so we can parse all scripts in parallel and replay preparsing in deterministic order.
		struct BulkScriptLoadGuard
		{
			bool active{true};
			BulkScriptLoadGuard() { C4AulScriptEngine::Active().BeginBulkLoad(); }
			void Finish()
			{
				if (active)
				{
					active = false;
					C4AulScriptEngine::Active().EndBulkLoad();
				}
			}
			~BulkScriptLoadGuard()
			{
				if (active)
					C4AulScriptEngine::Active().CancelBulkLoad();
			}
		} bulk_script_guard;

		// system scripts
		if (!InitScriptEngine())
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}
		SetInitProgress(8);

		// Scenario components
		if (!LoadScenarioComponents())
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}
		SetInitProgress(9);

		// join local players for regular games
		// should be done before record/replay is initialized, so the players are stored in PlayerInfos.txt
		// for local savegame resumes, players are joined into PlayerInfos and later associated in InitPlayers
		if (!C4Application::Instance().Network.isEnabled())
		{
			if (!PlayerInfos.InitLocal())
			{
				LogFatal(LoadResStr("IDS_PRC_FAIL"));
				return false;
			}
		}

		// for replays, make sure teams are assigned correctly
		if (C4S.Head.Replay)
		{
			PlayerInfos.RecheckAutoGeneratedTeams(); // checks that all teams used in playerinfos exist
			Teams.RecheckPlayers();                  // syncs player list of teams with teams set in PlayerInfos
		}

		// set up control (inits Record/Replay)
		if (!InitControl())
		{
			return false;
		}

		// Graphics and fonts (may reinit main font, too)
		// redundant call in NETWORK2; but it may do scenario local overloads
		Log(LoadResStr("IDS_PRC_GFXRES"));
		if (!C4Application::Instance().GraphicsResource.Init())
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}
		SetInitProgress(12);

		// Definitions
		C4Application::Instance().GraphicsSystem.MessageBoard->FlushStartup();
		if (!InitDefs())
		{
			return false;
		}
		SetInitProgress(58);

		// Scenario scripts (and local system.ocg)
		C4AulScriptEngine::Active().GameScript.Load(ScenarioFile, C4CFN_Script, C4Config::Active().General.LanguageEx.c_str(), &ScenarioLangStringTable);
		// Map scripts
		MapScript.Load(ScenarioFile, C4CFN_MapScript, C4Config::Active().General.LanguageEx.c_str(), &ScenarioLangStringTable);
		// Scenario objects
		pScenarioObjectsScript->Load(ScenarioFile, C4CFN_ScenarioObjectsScript, C4Config::Active().General.LanguageEx.c_str(), &ScenarioLangStringTable);
		// After defs to get overloading priority
		if (!LoadAdditionalSystemGroup(ScenarioFile))
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}
		SetInitProgress(60);

		// Parse all loaded scripts in parallel and finish preparsing in deterministic order
		// before player controls and scenario parameters register their global constants.
		bulk_script_guard.Finish();

		// Final init for loaded player commands. Before linking scripts, so CON_* constants are registered
		PlayerControlDefs.FinalInit();

		// Register constants for scenario options
		ScenarioParameterDefs.RegisterScriptConstants(Parameters.ScenarioParameters);

		// Now that all controls and assignments are known, resolve user overloads on control assignments
		if (!InitPlayerControlUserSettings())
		{
			return false;
		}
		// Sort assignments by priority. Should be done last, because the user should not see this order in the control config dialog
		PlayerControlUserAssignmentSets.SortAssignments();
		// (Theoretically, PlayerControlDefaultAssignmentSets could be cleared now. However, the amount of memory used is negligible)

		// Link scripts
		C4Application::Instance().GraphicsSystem.MessageBoard->FlushStartup();
		if (!LinkScriptEngine())
		{
			return false;
		}
		SetInitProgress(68);

		// Materials
		if (!InitMaterialTexture())
		{
			LogFatal(LoadResStr("IDS_PRC_MATERROR"));
			return false;
		}
		image_preloader.reset();
		SetInitProgress(74);

		// prepare script menus
		assert(!ScriptGuiRoot);
		ScriptGuiRoot = std::make_unique<C4ScriptGuiWindow>();
	}
	else if (load_sky)
	{
		// Sky needs graphics loaded, for shaders
		if (!C4Application::Instance().GraphicsResource.Init())
		{
			LogFatal(LoadResStr("IDS_PRC_FAIL"));
			return false;
		}
	}

	// Load section sounds
	C4Application::Instance().SoundSystem.LoadEffects(group, nullptr, true);

	// determine startup player and team count, which may be used for initial map generation
	if (!FrameCounter)
	{
		StartupPlayerCount = PlayerInfos.GetStartupCount();
		StartupTeamCount = Teams.GetStartupTeamCount(StartupPlayerCount);
	}

	// The Landscape is the last long chunk of loading time, so it's a good place to start the music fadeout
	if (init_mode == IM_Normal)
	{
		C4Application::Instance().MusicSystem.FadeOut(2000);
	}
	// Landscape
	Log(LoadResStr("IDS_PRC_LANDSCAPE"));
	C4Application::Instance().GraphicsSystem.MessageBoard->FlushStartup();
	bool landscape_loaded = false;
	if (!Landscape.Init(group, init_mode != IM_Normal, load_sky, landscape_loaded, !!C4S.Head.SaveGame))
	{
		TextureMap.ClearCachedPixels();
		LogFatal(LoadResStr("IDS_ERR_GBACK"));
		return false;
	}
	TextureMap.ClearCachedPixels();
	SetInitProgress(96);
	// the savegame flag is set if runtime data is present, in which case this is to be used
	// except for scenario sections
	if (landscape_loaded && (!C4S.Head.SaveGame || init_mode == IM_Section))
	{
		Landscape.ScenarioInit();
	}
	// clear old landscape data
	if (init_mode != IM_Normal && landscape_loaded)
	{
		PXS.Clear();
		MassMover.Clear();
	}
	SetInitProgress(89);
	// Init main object list
	Objects.Init(Landscape.GetWidth(), Landscape.GetHeight());

	// Pathfinder
	if (init_mode == IM_Normal)
	{
		PathFinder.Init(Landscape, &TransferZones);
	}
	SetInitProgress(90);

	// PXS
	if (group.FindEntry(C4CFN_PXS))
	{
		if (!PXS.Load(group))
		{
			LogFatal(LoadResStr("IDS_ERR_PXS"));
			return false;
		}
	}
	SetInitProgress(91);

	// MassMover
	if (group.FindEntry(C4CFN_MassMover))
	{
		if (!MassMover.Load(group))
		{
			LogFatal(LoadResStr("IDS_ERR_MOVER"));
			return false;
		}
	}
	SetInitProgress(92);

	// definition value overloads
	// TODO: Remove this function? We could move value to script and allow it through regular overloads
	if (init_mode == IM_Normal)
	{
		InitValueOverloads();
	}

	// runtime data
	if (!CompileRuntimeData(group, init_mode, C4S.Head.SaveGame, C4S.Head.NetworkGame, numbers))
	{
		LogFatal(LoadResStr("IDS_PRC_FAIL"));
		return false;
	}

	SetInitProgress(93);

	// Load round results
	if (init_mode == IM_Normal)
	{
		if (group.FindEntry(C4CFN_RoundResults))
		{
			if (!RoundResults.Load(group, C4CFN_RoundResults))
			{
				LogFatal(LoadResStr("IDS_ERR_ERRORLOADINGROUNDRESULTS"));
				return false;
			}
		}
		else
		{
			RoundResults.Init();
		}
		// Per-scenario flag, ignored in sections.
		EvaluateOnAbort = C4S.Game.EvaluateOnAbort;
	}

	// Denumerate game data pointers
	if (init_mode == IM_Normal) C4AulScriptEngine::Active().Denumerate(numbers);
	if (init_mode == IM_Normal) GlobalSoundModifier.Denumerate(numbers);

	numbers->Denumerate();
	if (init_mode == IM_Normal)
	{
		ScriptGuiRoot->Denumerate(numbers);
	}

	// Object.PostLoad must happen after number->Denumerate(), becuase UpdateFace() will access Action proplist,
	// which might have a non-denumerated prototype otherwise
	Objects.PostLoad(init_mode == IM_Section, numbers);

	// Check object enumeration
	if (!CheckObjectEnumeration())
	{
		return false;
	}

	// Okay; everything in denumerated state from now on
	PointersDenumerated = true;

	// scenario objects script
	if (!GameText.GetData() && pScenarioObjectsScript && pScenarioObjectsScript->GetPropList())
	{
		pScenarioObjectsScript->GetPropList()->Call(PSF_InitializeObjects);
	}

	// Environment
	if (!C4S.Head.NoInitialize && landscape_loaded)
	{
		Log(LoadResStr("IDS_PRC_ENVIRONMENT"));
		InitVegetation();
		InitInEarth();
		InitAnimals();
		InitEnvironment();
		InitRules();
		InitGoals();
		Landscape.PostInitMap();
	}
	SetInitProgress(94);

	// Weather
	if (landscape_loaded)
	{
		Weather.Init(!C4S.Head.SaveGame);
	}
	SetInitProgress(96);

	// close any gfx groups, because they are no longer needed (after sky is initialized)
	C4Application::Instance().GraphicsResource.CloseFiles();

	if (init_mode == IM_Normal) // reload doesn't affect the music (takes too long)
	{
		// Music
		C4Application::Instance().MusicSystem.InitForScenario(ScenarioFile);
		C4Application::Instance().MusicSystem.UpdateVolume();
		if (C4Config::Active().Sound.RXMusic)
		{
			// Play something that is not Frontend.mid
			C4Application::Instance().MusicSystem.Play();
		}
		else
		{
			C4Application::Instance().MusicSystem.Stop();
		}
		SetInitProgress(97);
	}

	// Keep background menu pre-warmers paused during gameplay; C4Startup::DoStartup() resumes them in the menu.
	prewarm_pause_guard.keep_paused = true;
	return true;
}

bool C4Game::InitGameFinal(InitMode init_mode)
{
	// Validate object owners & assign loaded info objects
	Objects.ValidateOwners();
	Objects.AssignInfo();
	Objects.AssignLightRange(); // update FoW-repellers

	// Ambience init (before scenario construction, so the scenario can easily modify ambience in Initialize)
	if (!C4S.Head.SaveGame)
	{
		C4AulScriptEngine::Active().GameScript.Call(PSF_InitializeAmbience);
	}

	// Script constructor call
	int32_t object_count = Objects.ObjectCount();
	if (!C4S.Head.SaveGame)
	{
		C4AulScriptEngine::Active().GameScript.Call(PSF_Initialize);
	}
	if (Objects.ObjectCount() != object_count)
	{
		fScriptCreatedObjects = true;
	}

	// Player final init
	C4Player *player;
	for (player = Players.First; player; player = player->Next)
	{
		if (init_mode == IM_ReInit)
		{
			player->ScenarioInit();
		}
		player->FinalInit(!C4S.Head.SaveGame, C4S.Head.SaveGame);
	}

	// Create viewports
	if (init_mode == IM_Normal)
	{
		for (player = Players.First; player; player = player->Next)
		{
			if (player->LocalControl)
			{
				C4Application::Instance().Viewports.CreateViewport(player->Number);
			}
		}
		// Check fullscreen viewports
		C4Application::Instance().FullScreen.ViewportCheck();
		// update halt state
		C4Application::Instance().Console.UpdateHaltCtrls(!!HaltCount);

		// Host: players without connected clients: remove via control queue
		if (C4Application::Instance().Network.isEnabled() && C4Application::Instance().Network.isHost())
		{
			for (int32_t cnt = 0; cnt < Players.GetCount(); cnt++)
			{
				if (Players.GetByIndex(cnt)->AtClient < 0)
				{
					Players.Remove(Players.GetByIndex(cnt), true, false);
				}
			}
		}

		// It should be safe now to reload stuff
		if (pFileMonitor)
		{
			pFileMonitor->StartMonitoring();
		}
	}
	return true;
}

bool C4Game::InitScriptEngine()
{
	// engine functions
	InitCoreFunctionMap(&C4AulScriptEngine::Active());
	InitObjectFunctionMap(&C4AulScriptEngine::Active());
	InitGameFunctionMap(&C4AulScriptEngine::Active());
	MapScript.InitFunctionMap(&C4AulScriptEngine::Active());
	C4PlayerScript::RegisterWithEngine(&C4AulScriptEngine::Active());

	// system functions: check if system group is open
	if (!C4Application::Instance().OpenSystemGroup())
	{
		LogFatal(LoadResStr("IDS_ERR_INVALIDSYSGRP"));
		return false;
	}
	C4Group &File = C4Application::Instance().SystemGroup;

	// get scripts
	std::string filename;
	File.ResetSearch();
	while (File.FindNextEntry(C4CFN_ScriptFiles, &filename, nullptr, !!filename.size()))
	{
		// host will be destroyed by script engine, so drop the references
		C4ScriptHost *script_host = new C4ExtraScriptHost();
		script_host->Reg2List(&C4AulScriptEngine::Active());
		script_host->Load(File, filename.c_str(), C4Config::Active().General.LanguageEx.c_str(), &MainSysLangStringTable);
	}

	// if it's a physical group: watch out for changes
	if (!File.IsPacked() && C4Game::Active().pFileMonitor)
	{
		C4Game::Active().pFileMonitor->AddDirectory(File.GetFullName().c_str());
	}

	// Prepare host for Objects.c script
	pScenarioObjectsScript = new C4ScenarioObjectsScriptHost();
	pScenarioObjectsScript->Reg2List(&C4AulScriptEngine::Active());

	C4Value scen_obj_script_val;
	scen_obj_script_val.SetPropList(pScenarioObjectsScript->GetPropList());
	C4AulScriptEngine::Active().RegisterGlobalConstant("ScenarioObjects", scen_obj_script_val);

	// load standard clonk names
	Names.Load(File, C4CFN_Names);

	return true;
}

bool C4Game::LinkScriptEngine()
{
	// Link script engine (resolve includes/appends, generate code)
	C4AulScriptEngine::Active().Link(&Definitions);

	// display errors
	LogF("C4AulScriptEngine linked - %d line%s, %d warning%s, %d error%s",
		C4AulScriptEngine::Active().lineCnt, (C4AulScriptEngine::Active().lineCnt != 1 ? "s" : ""),
		C4AulScriptEngine::Active().warnCnt, (C4AulScriptEngine::Active().warnCnt != 1 ? "s" : ""),
		C4AulScriptEngine::Active().errCnt, (C4AulScriptEngine::Active().errCnt != 1 ? "s" : ""));

	// update material pointers
	MaterialMap.UpdateScriptPointers();
	
	if (C4AulDebug *pDebug = C4AulDebug::GetDebugger())
	{
		if (!pDebug->Listen(DebugPort, !!DebugWait))
		{
			return false;
		}
	}

	return true;
}

bool C4Game::ReLinkScriptEngine()
{
	C4AulScriptEngine::Active().ReLink(&Definitions);

	// update effect pointers
	Objects.UpdateScriptPointers();

	// update material pointers
	MaterialMap.UpdateScriptPointers();

	return true;
}

bool C4Game::InitPlayers(C4ValueNumbers * numbers)
{
	int32_t player_count = 0;

	if (C4S.Head.NetworkRuntimeJoin)
	{
		// Load players to restore from scenario
		C4PlayerInfoList LocalRestorePlayerInfos;
		LocalRestorePlayerInfos.Load(ScenarioFile, C4CFN_SavePlayerInfos, &ScenarioLangStringTable);
		// -- runtime join player restore
		// all restore functions will be executed on RestorePlayerInfos, because the main playerinfos may be more up-to-date
		// extract all players to temp store and update filenames to point there
		if (!LocalRestorePlayerInfos.RecreatePlayerFiles())
		{
			LogFatal(LoadResStr("IDS_ERR_NOPLRFILERECR"));
			return false;
		}
		// recreate the files
		if (!LocalRestorePlayerInfos.RecreatePlayers(numbers))
		{
			LogFatal(LoadResStr("IDS_ERR_NOPLRNETRECR"));
			return false;
		}
	}
	else if (RestorePlayerInfos.GetActivePlayerCount(true))
	{
		// -- savegame player restore
		// for savegames or regular scenarios with restore infos, the player info list should have been loaded from the savegame
		// or got restored from game text in OpenScenario()
		// merge restore player info into main player info list now
		// -for single-host games, this will move all infos
		// -for network games, it will merge according to savegame association done in the lobby
		// for all savegames, script players get restored by adding one new script player for earch savegame script player to the host
		if (!PlayerInfos.RestoreSavegameInfos(RestorePlayerInfos))
		{
			LogFatal(LoadResStr("IDS_ERR_NOPLRSAVEINFORECR"));
			return false;
		}
		RestorePlayerInfos.Clear();
		// try to associate local filenames (non-net+replay) or resources (net) with all player infos
		if (!PlayerInfos.RecreatePlayerFiles())
		{
			LogFatal(LoadResStr("IDS_ERR_NOPLRFILERECR"));
			return false;
		}
		// recreate players by joining all players whose joined-flag is already set
		if (!PlayerInfos.RecreatePlayers(numbers))
		{
			LogFatal(LoadResStr("IDS_ERR_NOPLRSAVERECR"));
			return false;
		}
	}

	// any regular non-net non-replay game: Do the normal control queue join
	// this includes additional player joins in savegames
	if (!C4Application::Instance().Network.isEnabled() && !C4Application::Instance().Control.NoInput())
	{
		if (!PlayerInfos.LocalJoinUnjoinedPlayersInQueue())
		{
			// error joining local players - either join was done earlier somehow,
			// or the player count check will soon end this round
		}
	}

	// non-replay player joins will be done by player info list when go tick is reached
	// this is handled by C4Network2Players and needs no further treatment here
	// set iPlrCnt for player count check in host/single games
	player_count = PlayerInfos.GetJoinIssuedPlayerCount();

	// Check valid participating player numbers (host/single only)
	if (!C4Application::Instance().Network.isEnabled() || (C4Application::Instance().Network.isHost() && !fLobby))
	{
#ifndef USE_CONSOLE
		// No players in fullscreen
		if (player_count == 0)
		{
			if (!C4Application::Instance().isEditor && !C4Application::Instance().Control.NoInput())
			{
				LogFatal(LoadResStr("IDS_CNS_NOFULLSCREENPLRS")); return false;
			}
		}
#endif
		// Too many players
		if (player_count > C4Game::Active().Parameters.MaxPlayers)
		{
			if (!C4Application::Instance().isEditor)
			{
				LogFatal(FormatString(LoadResStr("IDS_PRC_TOOMANYPLRS"),C4Game::Active().Parameters.MaxPlayers).c_str());
				return false;
			}
			else
			{
				C4Application::Instance().Console.Message(FormatString(LoadResStr("IDS_PRC_TOOMANYPLRS"),C4Game::Active().Parameters.MaxPlayers).c_str());
			}
		}
	}
	// Console and no real players: halt
	if (C4Application::Instance().Console.Active)
	{
		if (!fLobby)
		{
			if (!(PlayerInfos.GetActivePlayerCount(false) - PlayerInfos.GetActiveScriptPlayerCount(true, false)))
			{
				++HaltCount;
			}
		}
	}
	return true;
}

bool C4Game::InitControl()
{
	// update random seed
	if (C4S.Head.NetworkGame || C4S.Head.Replay)
	{
		RandomSeed = C4S.Head.RandomSeed;
	}
	else if (C4Application::Instance().HasFixedSeed)
	{
		// --seed: reproducible local game (ignored for network games and replays)
		RandomSeed = C4Application::Instance().FixedSeed;
	}
	// Randomize
	FixRandom(RandomSeed);

	// Replay?
	if (C4S.Head.Replay)
	{
		// no joins
		PlayerFilenames.clear();
		// start playback
		if (!C4Application::Instance().Control.InitReplay(ScenarioFile))
		{
			return false;
		}
		// no record!
		Record = false;
	}
	else if (C4Application::Instance().Network.isEnabled())
	{
		// initialize
		if (!C4Application::Instance().Control.InitNetwork(Clients.getLocal()))
		{
			return false;
		}
		// league? always record
		if (Parameters.isLeague())
		{
			Record = true;
		}
	}
	// Otherwise: local game
	else
	{
		// init
		if (!C4Application::Instance().Control.InitLocal(Clients.getLocal()))
		{
			return false;
		}
	}

	// record?
	if (Record)
	{
		if (!C4Application::Instance().Control.StartRecord(true, Parameters.doStreaming()))
		{
			// Special: If this happens for a league host, the game must not start.
			if (C4Application::Instance().Network.isEnabled() && C4Application::Instance().Network.isHost() && Parameters.isLeague())
			{
				LogFatal(LoadResStr("IDS_ERR_NORECORD"));
				return false;
			}
			else
			{
				Log(LoadResStr("IDS_ERR_NORECORD"));
			}
		}
	}

	return true;
}

int32_t ListExpandValids(C4IDList &rlist,
                         C4ID *idlist, int32_t maxidlist)
{
	int32_t cnt, cnt2, ccount, cpos;
	for (cpos = 0, cnt = 0; rlist.GetID(cnt); cnt++)
	{
		if (C4Id2Def(rlist.GetID(cnt,&ccount)))
		{
			for (cnt2 = 0; cnt2 < ccount; cnt2++)
			{
				if (cpos < maxidlist)
				{
					idlist[cpos] = rlist.GetID(cnt);
					cpos++;
				}
			}
		}
	}
	return cpos;
}

bool C4Game::PlaceInEarth(C4ID id)
{
	int32_t cnt, tx, ty;
	for (cnt = 0; cnt < 35; cnt++) // cheap trys
	{
		tx = Random(Landscape.GetWidth());
		ty = Random(Landscape.GetHeight());
		if (GBackMat(tx, ty) == MEarth)
		{
			if (CreateObject(id, nullptr, NO_OWNER, tx, ty, Random(360)))
			{
				return true;
			}
		}
	}
	return false;
}

static bool PlaceVegetation_GetRandomPoint(int32_t iX, int32_t iY, int32_t iWdt, int32_t iHgt, C4PropList * shape_proplist, C4PropList * out_pos_proplist, int32_t *piTx, int32_t *piTy)
{
	// Helper for C4Game::PlaceVegetation: return random position in rectangle. Use shape_proplist if provided.
	if (shape_proplist && out_pos_proplist)
	{
		C4AulParSet pars(C4VPropList(out_pos_proplist));
		if (!shape_proplist->Call(P_GetRandomPoint, &pars)) return false;
		*piTx = out_pos_proplist->GetPropertyInt(P_x);
		*piTy = out_pos_proplist->GetPropertyInt(P_y);
	}
	else
	{
		*piTx = iX + Random(iWdt);
		*piTy = iY + Random(iHgt);
	}
	return true;
}

static bool PlaceVegetation_IsPosInBounds(int32_t iTx, int32_t iTy, int32_t iX, int32_t iY, int32_t iWdt, int32_t iHgt, C4PropList * shape_proplist)
{
	if (shape_proplist)
	{
		// check using shape proplist
		C4AulParSet pars(C4VInt(iTx), C4VInt(iTy));
		if (!shape_proplist->Call(P_IsPointContained, &pars)) return false;
	}
	else
	{
		// check using bounds rect
		if (iTy < iY) return false;
	}
	return true;
}

C4Object* C4Game::PlaceVegetation(C4PropList * PropList, int32_t x, int32_t y, int32_t wdt, int32_t hgt, int32_t growth, C4PropList * shape_proplist, C4PropList * out_pos_proplist)
{
	int32_t cnt, iTx, iTy, iMaterial;

	// Get definition
	C4Def* pDef;
	if (!PropList || !(pDef = PropList->GetDef())) return nullptr;

	// No growth specified: full growth
	if (growth <= 0)
	{
		growth = FullCon;
	}

	// Place by placement type
	switch (PropList->GetPropertyInt(P_Placement))
	{

		// Surface soil
	case C4D_Place_Surface:
		for (cnt = 0; cnt < 20; cnt++)
		{
			// Random hit within target area
			if (!PlaceVegetation_GetRandomPoint(x, y, wdt, hgt, shape_proplist, out_pos_proplist, &iTx, &iTy)) break;
			// Above tunnel
			while ((iTy > 0) && Landscape.GetBackPix(iTx, iTy) == 0) iTy--;
			// Above semi solid
			if (!AboveSemiSolid(iTx, iTy) || !Inside<int32_t>(iTy, 50,Landscape.GetHeight()-50))
				continue;
			// Still inside bounds?
			if (!PlaceVegetation_IsPosInBounds(iTx, iTy, x, y, wdt, hgt, shape_proplist)) continue;
			// Free above
			if (GBackSemiSolid(iTx, iTy-pDef->Shape.Hgt) || GBackSemiSolid(iTx, iTy-pDef->Shape.Hgt/2))
				continue;
			// Free upleft and upright
			if (GBackSemiSolid(iTx-pDef->Shape.Wdt/2, iTy-pDef->Shape.Hgt*2/3) || GBackSemiSolid(iTx+pDef->Shape.Wdt/2, iTy-pDef->Shape.Hgt*2/3))
				continue;
			// Soil check
			iTy += 3; // two pix into ground
			iMaterial = GBackMat(iTx, iTy);
			if (iMaterial!=MNone) if (MaterialMap.Map[iMaterial].Soil)
				{
					iTy += 5;
					return CreateObjectConstruction(PropList, nullptr, NO_OWNER, iTx, iTy, growth);
				}
		}
		break;

		// Underwater
	case C4D_Place_Liquid:
		// Random range
		if (!PlaceVegetation_GetRandomPoint(x, y, wdt, hgt, shape_proplist, out_pos_proplist, &iTx, &iTy)) return nullptr;
		// Find liquid
		if (!FindSurfaceLiquid(iTx, iTy, pDef->Shape.Wdt, pDef->Shape.Hgt))
			if (!FindLiquid(iTx, iTy, pDef->Shape.Wdt, pDef->Shape.Hgt))
				return nullptr;
		// Liquid bottom
		if (!SemiAboveSolid(iTx, iTy)) return nullptr;
		iTy += 3;
		// Still inside bounds?
		if (!PlaceVegetation_IsPosInBounds(iTx, iTy, x, y, wdt, hgt, shape_proplist)) return nullptr;
		// Create object
		return CreateObjectConstruction(PropList, nullptr, NO_OWNER, iTx, iTy, growth);
		break;

		// Underground/Tunnel
	case C4D_Place_Subsurface:
		for (cnt = 0; cnt < 5; cnt++)
		{
			// Random range
			if (!PlaceVegetation_GetRandomPoint(x, y, wdt, hgt, shape_proplist, out_pos_proplist, &iTx, &iTy)) break;
			// Find tunnel
			if (!FindTunnel(iTx, iTy, pDef->Shape.Wdt, pDef->Shape.Hgt))
				continue;
			// Tunnel bottom
			if (!AboveSemiSolid(iTx, iTy)) continue;
			// Still inside bounds?
			if (!PlaceVegetation_IsPosInBounds(iTx, iTy, x, y, wdt, hgt, shape_proplist)) continue;
			// Soil check
			iTy += 3; // two pix into ground
			iMaterial = GBackMat(iTx, iTy);
			if (iMaterial!=MNone) if (MaterialMap.Map[iMaterial].Soil)
				{
					// Create object
					iTy += 5;
					return CreateObjectConstruction(PropList, nullptr, NO_OWNER, iTx, iTy, growth);
				}
		}
		[[fallthrough]];

		// Under- or aboveground
	case C4D_Place_BothSurface:
		for (cnt = 0; cnt < 20; cnt++)
		{
			// Random hit within target area
			if (!PlaceVegetation_GetRandomPoint(x, y, wdt, hgt, shape_proplist, out_pos_proplist, &iTx, &iTy)) break;
			// Above semi solid
			if (!AboveSemiSolid(iTx, iTy) || !Inside<int32_t>(iTy, 50,Landscape.GetHeight()-50))
				continue;
			// Free above
			if (GBackSemiSolid(iTx, iTy-pDef->Shape.Hgt) || GBackSemiSolid(iTx, iTy-pDef->Shape.Hgt/2))
				continue;
			// Still inside bounds?
			if (!PlaceVegetation_IsPosInBounds(iTx, iTy, x, y, wdt, hgt, shape_proplist))
				continue;
			// Free upleft and upright
			if (GBackSemiSolid(iTx-pDef->Shape.Wdt/2, iTy-pDef->Shape.Hgt*2/3) || GBackSemiSolid(iTx+pDef->Shape.Wdt/2, iTy-pDef->Shape.Hgt*2/3))
				continue;
			// Soil check
			iTy += 3; // two pix into ground
			iMaterial = GBackMat(iTx, iTy);
			if (iMaterial!=MNone) if (MaterialMap.Map[iMaterial].Soil)
				{
					iTy += 5;
					return CreateObjectConstruction(PropList, nullptr, NO_OWNER, iTx, iTy, growth);
				}
		}

	}

	// Undefined placement type
	return nullptr;
}

C4Object* C4Game::PlaceAnimal(C4PropList* PropList)
{
	C4Def * pDef;
	if (!PropList || !(pDef = PropList->GetDef())) return nullptr;
	int32_t iX, iY;
	// Placement
	switch (PropList->GetPropertyInt(P_Placement))
	{
		// Running free
	case C4D_Place_Surface:
		iX = Random(Landscape.GetWidth()); iY = Random(Landscape.GetHeight());
		if (!FindSolidGround(iX, iY, pDef->Shape.Wdt)) return nullptr;
		break;
		// In liquid
	case C4D_Place_Liquid:
		iX = Random(Landscape.GetWidth()); iY = Random(Landscape.GetHeight());
		if (!FindSurfaceLiquid(iX, iY, pDef->Shape.Wdt, pDef->Shape.Hgt))
			if (!FindLiquid(iX, iY, pDef->Shape.Wdt, pDef->Shape.Hgt))
				return nullptr;
		iY += pDef->Shape.Hgt/2;
		break;
		// Floating in air
	case C4D_Place_Air:
		iX = Random(Landscape.GetWidth());
		for (iY = 0; (iY<Landscape.GetHeight()) && !GBackSemiSolid(iX, iY); iY++) {}
		if (iY <= 0) return nullptr;
		iY = Random(iY);
		break;
	default:
		return nullptr;
	}
	// Create object
	return CreateObject(PropList, nullptr, NO_OWNER, iX, iY);
}

void C4Game::InitInEarth()
{
	const int32_t maxvid = 100;
	int32_t cnt, vidnum;
	C4ID vidlist[maxvid];
	// Amount
	int32_t amt=(Landscape.GetWidth()*Landscape.GetHeight()/5000)*C4S.Landscape.InEarthLevel.Evaluate()/100;
	// List all valid IDs from C4S
	vidnum = ListExpandValids(C4S.Landscape.InEarth, vidlist, maxvid);
	// Place
	if (vidnum > 0)
		for (cnt = 0; cnt < amt; cnt++)
			PlaceInEarth(vidlist[Random(vidnum)]);

}

void C4Game::InitVegetation()
{
	const int32_t maxvid = 100;
	int32_t cnt, vidnum;
	C4ID vidlist[maxvid];
	// Amount
	int32_t amt=(Landscape.GetWidth()/50)*C4S.Landscape.VegLevel.Evaluate()/100;
	// Get percentage vidlist from C4S
	vidnum = ListExpandValids(C4S.Landscape.Vegetation, vidlist, maxvid);
	// Place vegetation
	if (vidnum > 0)
	{
		for (cnt = 0; cnt < amt; cnt++)
		{
			PlaceVegetation(C4Id2Def(vidlist[Random(vidnum)]),0, 0,Landscape.GetWidth(),Landscape.GetHeight(),-1, nullptr, nullptr);
		}
	}
}

void C4Game::InitAnimals()
{
	int32_t cnt, cnt2;
	C4ID idAnimal; int32_t iCount;
	// Place animals
	for (cnt = 0; (idAnimal = C4S.Animals.FreeLife.GetID(cnt,&iCount)); cnt++)
	{
		for (cnt2 = 0; cnt2 < iCount; cnt2++)
		{
			PlaceAnimal(C4Id2Def(idAnimal));
		}
	}
	// Place nests
	for (cnt = 0; (idAnimal = C4S.Animals.EarthNest.GetID(cnt,&iCount)); cnt++)
	{
		for (cnt2 = 0; cnt2 < iCount; cnt2++)
		{
			PlaceInEarth(idAnimal);
		}
	}
}


bool C4Game::LoadScenarioComponents()
{
	// Info
	Info.Load(ScenarioFile, C4CFN_Info);
	// Overload clonk names from scenario file
	if (ScenarioFile.EntryCount(C4CFN_Names))
	{
		Names.Load(ScenarioFile, C4CFN_Names);
	}
	// scenario sections
	std::string filename;
	ScenarioFile.ResetSearch();
	while (ScenarioFile.FindNextEntry(C4CFN_ScenarioSections, &filename, nullptr, !!filename.size()))
	{
		// get section name
		std::string section_name;
		int32_t wildcard_pos = SCharPos('*', C4CFN_ScenarioSections);
		section_name = filename.c_str() + wildcard_pos;
		RemoveExtension(&section_name);
		if (section_name.size()>C4MaxName || !section_name.size())
		{
			DebugLog("invalid section name");
			LogFatal(FormatString(LoadResStr("IDS_ERR_SCENSECTION"), filename.c_str()).c_str());
			return false;
		}
		// load this section into temp store
		auto section = std::make_unique<C4ScenarioSection>(section_name.c_str());
		if (!section->ScenarioLoad(filename.c_str(), false))
		{
			LogFatal(FormatString(LoadResStr("IDS_ERR_SCENSECTION"), filename.c_str()).c_str());
			return false;
		}
		ScenarioSections.push_back(std::move(section));
	}
	// Success
	return true;
}

bool C4Game::LoadAdditionalSystemGroup(C4Group &parent_group)
{
	// called for scenario local and definition local System.ocg groups
	C4Group SysGroup;
	std::string filename;
	if (SysGroup.OpenAsChild(&parent_group, C4CFN_System))
	{
		C4LangStringTable *local_strings = new C4LangStringTable();
		C4Application::Instance().Languages.LoadComponentHost(local_strings, SysGroup, C4CFN_ScriptStringTbl, C4Config::Active().General.LanguageEx.c_str());
		// load custom scenario control definitions
		if (SysGroup.FindEntry(C4CFN_PlayerControls))
		{
			Log(LoadResStr("IDS_PRC_LOADSCEPLRCTRL"));
			C4PlayerControlFile PlayerControlFile;
			if (!PlayerControlFile.Load(SysGroup, C4CFN_PlayerControls, local_strings))
			{
				// non-fatal error here
				Log(LoadResStr("IDS_PRC_LOADSCEPLRCTRLFAIL"));
			}
			else
			{
				// local definitions loaded successfully - merge into global definitions
				PlayerControlDefs.MergeFrom(PlayerControlFile.GetControlDefs());
				PlayerControlDefaultAssignmentSets.MergeFrom(PlayerControlFile.GetAssignmentSets(), C4PlayerControlAssignmentSet::MM_LowPrio);
				PlayerControlDefaultAssignmentSets.ResolveRefs(&PlayerControlDefs);
			}
		}
		// load all scripts in there
		SysGroup.ResetSearch();
		while (SysGroup.FindNextEntry(C4CFN_ScriptFiles, &filename, nullptr, !!filename.size()))
		{
			// host will be destroyed by script engine, so drop the references
			C4ScriptHost *script_host = new C4ExtraScriptHost();
			script_host->Reg2List(&C4AulScriptEngine::Active());
			script_host->Load(SysGroup, filename.c_str(), C4Config::Active().General.LanguageEx.c_str(), local_strings);
		}
		// if it's a physical group: watch out for changes
		if (!SysGroup.IsPacked() && C4Game::Active().pFileMonitor)
		{
			C4Game::Active().pFileMonitor->AddDirectory(SysGroup.GetFullName().c_str());
		}
		SysGroup.Close();
		// release string table if no longer used
		local_strings->DelRef();
	}
	return true;
}

bool C4Game::InitKeyboard()
{
	C4CustomKey::CodeList Keys;

	// clear previous
	KeyboardInput.Clear();

	// globals
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F3                ), "MusicToggle",            C4KeyScope(KEYSCOPE_Generic | KEYSCOPE_Gui),    new C4KeyCB  <C4MusicSystem>   (C4Application::Instance().MusicSystem, &C4MusicSystem::ToggleOnOff)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F9                ), "Screenshot",             C4KeyScope(KEYSCOPE_Fullscreen | KEYSCOPE_Gui), new C4KeyCBEx<C4GraphicsSystem, bool>(C4Application::Instance().GraphicsSystem, false, &C4GraphicsSystem::SaveScreenshotKey)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F9,   KEYS_Control), "ScreenshotEx",           KEYSCOPE_Fullscreen, new C4KeyCBEx<C4GraphicsSystem, bool>(C4Application::Instance().GraphicsSystem, true, &C4GraphicsSystem::SaveScreenshotKey)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_C,      KEYS_Alt), "ToggleChat",             C4KeyScope(KEYSCOPE_Generic | KEYSCOPE_Gui),    new C4KeyCB  <C4Game>   (*this, &C4Game::ToggleChat)));

	// main ingame
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F1                ), "ToggleShowHelp",         KEYSCOPE_Generic,    new C4KeyCB  <C4GraphicsSystem>(C4Application::Instance().GraphicsSystem, &C4GraphicsSystem::ToggleShowHelp)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F4                ), "NetClientListDlgToggle", KEYSCOPE_Generic,    new C4KeyCB  <C4Network2>      (C4Application::Instance().Network, &C4Network2::ToggleClientListDlg)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F5                ), "ZoomIn",                 KEYSCOPE_Generic,    new C4KeyCB  <C4ViewportList>  (C4Application::Instance().Viewports, &C4ViewportList::ViewportZoomIn)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F6                ), "ZoomOut",                KEYSCOPE_Generic,    new C4KeyCB  <C4ViewportList>  (C4Application::Instance().Viewports, &C4ViewportList::ViewportZoomOut)));

	// debug mode & debug displays
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F5,   KEYS_Control), "DbgModeToggle",          KEYSCOPE_Generic,    new C4KeyCB  <C4Game>          (*this, &C4Game::ToggleDebugMode)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F6,   KEYS_Control), "DbgShowVtxToggle",       KEYSCOPE_Generic,    new C4KeyCB  <C4GraphicsSystem>(C4Application::Instance().GraphicsSystem, &C4GraphicsSystem::ToggleShowVertices)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F7,   KEYS_Control), "DbgShowActionToggle",    KEYSCOPE_Generic,    new C4KeyCB  <C4GraphicsSystem>(C4Application::Instance().GraphicsSystem, &C4GraphicsSystem::ToggleShowAction)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_F8,   KEYS_Control), "DbgShow8BitSurface", KEYSCOPE_Generic,    new C4KeyCB  <C4GraphicsSystem>(C4Application::Instance().GraphicsSystem, &C4GraphicsSystem::ToggleShow8BitSurface)));

	// playback speed - improve...
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_ADD,      KEYS_Shift), "GameSpeedUp",          KEYSCOPE_Generic,    new C4KeyCB  <C4Game>          (*this, &C4Game::SpeedUp)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_SUBTRACT, KEYS_Shift), "GameSlowDown",         KEYSCOPE_Generic,    new C4KeyCB  <C4Game>          (*this, &C4Game::SlowDown)));

	// fullscreen menu
	Keys.clear(); Keys.emplace_back(K_LEFT);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Left(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuLeft",     KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuLeft, &C4FullScreen::MenuKeyControl)));
	Keys.clear(); Keys.emplace_back(K_RIGHT);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Right(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuRight",    KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuRight, &C4FullScreen::MenuKeyControl)));
	Keys.clear(); Keys.emplace_back(K_UP);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Up(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuUp",       KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuUp, &C4FullScreen::MenuKeyControl)));
	Keys.clear(); Keys.emplace_back(K_DOWN);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Down(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuDown",     KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuDown, &C4FullScreen::MenuKeyControl)));
	Keys.clear(); Keys.emplace_back(K_SPACE); Keys.emplace_back(K_RETURN);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Ok(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuOK",       KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuEnter, &C4FullScreen::MenuKeyControl))); // name used by PlrControlKeyName
	Keys.clear(); Keys.emplace_back(K_ESCAPE);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Cancel(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuCancel",   KEYSCOPE_FullSMenu,  new C4KeyCBEx<C4FullScreen, uint8_t>   (C4Application::Instance().FullScreen, COM_MenuClose, &C4FullScreen::MenuKeyControl))); // name used by PlrControlKeyName
	Keys.clear(); Keys.emplace_back(K_SPACE);
	if (C4Config::Active().Controls.GamepadGuiControl) ControllerKeys::Any(Keys);
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "FullscreenMenuOpen",     KEYSCOPE_FreeView,   new C4KeyCB  <C4FullScreen>   (C4Application::Instance().FullScreen, &C4FullScreen::ActivateMenuMain))); // name used by C4MainMenu!
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_RIGHT             ), "FilmNextPlayer",         KEYSCOPE_FilmView,   new C4KeyCB  <C4ViewportList>(C4Application::Instance().Viewports, &C4ViewportList::ViewportNextPlayer)));

	// chat
	Keys.clear();
	Keys.emplace_back(K_RETURN);
	Keys.emplace_back(K_F2); // alternate chat key, if RETURN is blocked by player control
	KeyboardInput.RegisterKey(new C4CustomKey(Keys,                              "ChatOpen",               KEYSCOPE_Generic,    new C4KeyCBEx<C4MessageInput, bool>(MessageInput, false, &C4MessageInput::KeyStartTypeIn)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_RETURN, KEYS_Shift), "ChatOpen2Allies",        KEYSCOPE_Generic,    new C4KeyCBEx<C4MessageInput, bool>(MessageInput, true, &C4MessageInput::KeyStartTypeIn)));

	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_LEFT              ), "FreeViewScrollLeft",     KEYSCOPE_FreeView,   new C4KeyCBEx<C4ViewportList, C4Vec2D>(C4Application::Instance().Viewports, C4Vec2D(-5, 0), &C4ViewportList::FreeScroll)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_RIGHT             ), "FreeViewScrollRight",    KEYSCOPE_FreeView,   new C4KeyCBEx<C4ViewportList, C4Vec2D>(C4Application::Instance().Viewports, C4Vec2D(+5, 0), &C4ViewportList::FreeScroll)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_UP                ), "FreeViewScrollUp",       KEYSCOPE_FreeView,   new C4KeyCBEx<C4ViewportList, C4Vec2D>(C4Application::Instance().Viewports, C4Vec2D(0, -5), &C4ViewportList::FreeScroll)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_DOWN              ), "FreeViewScrollDown",     KEYSCOPE_FreeView,   new C4KeyCBEx<C4ViewportList, C4Vec2D>(C4Application::Instance().Viewports, C4Vec2D(0, +5), &C4ViewportList::FreeScroll)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_TAB               ), "ScoreboardToggle",       KEYSCOPE_Generic,    new C4KeyCB  <C4Scoreboard>(Scoreboard, &C4Scoreboard::KeyUserShow)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_ESCAPE            ), "GameAbort",              KEYSCOPE_Fullscreen, new C4KeyCB  <C4FullScreen>(C4Application::Instance().FullScreen, &C4FullScreen::KeyEscape)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_PAUSE             ), "FullscreenPauseToggle",  KEYSCOPE_Fullscreen, new C4KeyCB  <C4Game>(*this, &C4Game::TogglePause)));

	// console keys
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_PAUSE             ), "ConsolePauseToggle",     KEYSCOPE_Console,    new C4KeyCB  <C4Console>(C4Application::Instance().Console, &C4Console::TogglePause)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_ADD               ), "ToolsDlgGradeUp",        KEYSCOPE_Console,    new C4KeyCBEx<C4ToolsDlg, int32_t>(C4Application::Instance().Console.ToolsDlg, +5, &C4ToolsDlg::ChangeGrade)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_SUBTRACT          ), "ToolsDlgGradeDown",      KEYSCOPE_Console,    new C4KeyCBEx<C4ToolsDlg, int32_t>(C4Application::Instance().Console.ToolsDlg, -5, &C4ToolsDlg::ChangeGrade)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_M,  KEYS_Control), "ToolsDlgPopMaterial",    KEYSCOPE_Console,    new C4KeyCB  <C4ToolsDlg>(C4Application::Instance().Console.ToolsDlg, &C4ToolsDlg::PopMaterial)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_T,  KEYS_Control), "ToolsDlgPopTextures",    KEYSCOPE_Console,    new C4KeyCB  <C4ToolsDlg>(C4Application::Instance().Console.ToolsDlg, &C4ToolsDlg::PopTextures)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_I,  KEYS_Control), "ToolsDlgIFTToggle",      KEYSCOPE_Console,    new C4KeyCB  <C4ToolsDlg>(C4Application::Instance().Console.ToolsDlg, &C4ToolsDlg::ToggleIFT)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_W,  KEYS_Control), "ToolsDlgToolToggle",     KEYSCOPE_Console,    new C4KeyCB  <C4ToolsDlg>(C4Application::Instance().Console.ToolsDlg, &C4ToolsDlg::ToggleTool)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(K_DELETE            ), "EditCursorDelete",       KEYSCOPE_Console,    new C4KeyCB  <C4EditCursor>(C4Application::Instance().Console.EditCursor, &C4EditCursor::Delete)));

	// no default keys assigned
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "EditCursorModeToggle",   KEYSCOPE_Console,    new C4KeyCB  <C4EditCursor>(C4Application::Instance().Console.EditCursor, &C4EditCursor::ToggleMode)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "ChartToggle",            C4KeyScope(KEYSCOPE_Generic | KEYSCOPE_Gui),    new C4KeyCB  <C4Game>          (*this, &C4Game::ToggleChart)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "NetObsNextPlayer",       KEYSCOPE_FreeView,   new C4KeyCB  <C4ViewportList>(C4Application::Instance().Viewports, &C4ViewportList::ViewportNextPlayer)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "CtrlRateDown",           KEYSCOPE_Generic,    new C4KeyCBEx<C4GameControl, int32_t>(C4Application::Instance().Control, -1, &C4GameControl::KeyAdjustControlRate)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "CtrlRateUp",             KEYSCOPE_Generic,    new C4KeyCBEx<C4GameControl, int32_t>(C4Application::Instance().Control, +1, &C4GameControl::KeyAdjustControlRate)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "NetAllowJoinToggle",     KEYSCOPE_Generic,    new C4KeyCB  <C4Network2>      (C4Application::Instance().Network, &C4Network2::ToggleAllowJoin)));
	KeyboardInput.RegisterKey(new C4CustomKey(C4KeyCodeEx(KEY_Default         ), "NetStatsToggle",         KEYSCOPE_Generic,    new C4KeyCB  <C4GraphicsSystem>(C4Application::Instance().GraphicsSystem, &C4GraphicsSystem::ToggleShowNetStatus)));

	// load any custom keysboard overloads
	KeyboardInput.LoadCustomConfig();

	// done, success
	return true;
}

void C4Game::UpdateLanguage()
{
	// Reload System.ocg string table
	C4Application::Instance().Languages.LoadComponentHost(&MainSysLangStringTable, C4Application::Instance().SystemGroup, C4CFN_ScriptStringTbl, C4Config::Active().General.LanguageEx.c_str());
}

bool C4Game::InitPlayerControlSettings()
{
	// Load controls and default control sets
	C4PlayerControlFile PlayerControlFile;
	if (!PlayerControlFile.Load(C4Application::Instance().SystemGroup, C4CFN_PlayerControls, &MainSysLangStringTable))
	{
		LogFatal("[!]Error loading player controls");
		return false;
	}
	PlayerControlDefs = PlayerControlFile.GetControlDefs();
	PlayerControlDefaultAssignmentSets.Clear();
	PlayerControlDefaultAssignmentSets.MergeFrom(PlayerControlFile.GetAssignmentSets(), C4PlayerControlAssignmentSet::MM_Normal);
	PlayerControlDefaultAssignmentSets.ResolveRefs(&PlayerControlDefs);
	// Merge w/ config settings into user control sets
	// User settings will be cleared and re-merged again later after scenario/definition control overloads, but initialization
	//  is needed already for config dialogs
	if (!InitPlayerControlUserSettings())
	{
		return false;
	}
	return true;
}

bool C4Game::InitPlayerControlUserSettings()
{
	// Merge config control settings with user settings
	PlayerControlUserAssignmentSets.Clear();
	PlayerControlUserAssignmentSets.MergeFrom(PlayerControlDefaultAssignmentSets, C4PlayerControlAssignmentSet::MM_Inherit);
	PlayerControlUserAssignmentSets.MergeFrom(C4Config::Active().Controls.UserSets, C4PlayerControlAssignmentSet::MM_ConfigOverload);
	PlayerControlUserAssignmentSets.ResolveRefs(&PlayerControlDefs);
	return true;
}

C4Player *C4Game::JoinPlayer(const char *filename, int32_t at_client, const char *at_client_name, C4PlayerInfo *info)
{
	assert(info);
	C4Player *player;
	// Join
	if (!( player = Players.Join(filename, true, at_client, at_client_name, info, nullptr) ))
	{
		return nullptr;
	}
	// Player final init
	player->FinalInit(true);
	// Create player viewport
	if (player->LocalControl)
	{
		C4Application::Instance().Viewports.CreateViewport(player->Number);
	}
	// Check fullscreen viewports
	C4Application::Instance().FullScreen.ViewportCheck();
	// Update menus
	C4Application::Instance().Console.UpdateMenus();
	// Append player name to list of session player names (no duplicates)
	if (!IsModule(PlayerNames, player->GetName()))
	{
		if (!PlayerNames.empty())
		{
			PlayerNames += ";";
		}
		PlayerNames += player->GetName();
	}
	// Success
	return player;
}

void C4Game::OnPlayerJoinFinished()
{
	// Do the InitializePlayers callback once all player joins have finished with at least one human player
	if (!InitialPlayersJoined && !PlayerInfos.GetJoinPendingPlayerCount() && !Players.HasPlayerInTeamSelection() && (Players.GetCount(C4PT_User) > 0))
	{
		InitialPlayersJoined = true;
		GRBroadcast(PSF_InitializePlayers);
	}
}

void C4Game::FixRandom(uint64_t seed)
{
	FixedRandom(seed);
}

bool C4Game::DoGameOver()
{
	// Duplication safety
	if (GameOver)
	{
		return false;
	}
	// Flag, log, call
	GameOver = true;
	Log(LoadResStr("IDS_PRC_GAMEOVER"));
	GRBroadcast(PSF_OnGameOver);
	// Flag all surviving players as winners
	for (C4Player *pPlayer = Players.First; pPlayer; pPlayer = pPlayer->Next)
	{
		if (!pPlayer->Eliminated)
		{
			pPlayer->EvaluateLeague(false, true);
		}
	}
	// Immediately save config so mission access gained by this round is stored if the game crashes during shutdown
	// or in a following round
	C4Config::Active().Save();
	return true;
}

void C4Game::ShowGameOverDlg()
{
	// safety
	if (GameOverDlgShown)
	{
		return;
	}
	// flag, show
	GameOverDlgShown = true;
#ifndef USE_CONSOLE
	if (!C4Application::Instance().isEditor)
	{
		C4GameOverDlg *dialog = new C4GameOverDlg();
		dialog->SetDelOnClose();
		if (!dialog->Show(C4Application::Instance().pGUI, true))
		{
			delete dialog;
			C4Application::Instance().QuitGame();
		}
	}
#endif
}

void C4Game::SyncClearance()
{
	Objects.SyncClearance();
}

void C4Game::Synchronize(bool save_player_files, const std::function<void()> &save_game)
{
	// Log
	LogSilentF("Network: Synchronization (Frame %i) [PlrSave: %d]",FrameCounter, save_player_files);
	// callback to control (to start record)
	C4Application::Instance().Control.OnGameSynchronizing();
	// Fix random
	FixRandom(RandomSeed);
	// Synchronize members
	Definitions.Synchronize();
	Landscape.Synchronize();
	MassMover.Synchronize();
	Objects.Synchronize();
	// synchronize local player files if desired
	// this will reset any InActionTimes!
	// (not in replay mode)
	if (save_player_files && !C4Application::Instance().Control.isReplay())
	{
		Players.SynchronizeLocalFiles();
	}
	// callback to network
	if (C4Application::Instance().Network.isEnabled())
	{
		C4Application::Instance().Network.OnGameSynchronized();
	}
	if (save_game)
	{
		save_game();
	}
	// TransferZone synchronization: Must do this after dynamic creation to avoid synchronization loss
	// if OnSynchronized-callbacks do sync-relevant changes
	TransferZones.Synchronize();
}

bool C4Game::InitNetworkFromAddress(const char *address)
{
	std::string strRefQueryFailed(LoadResStr("IDS_NET_REFQUERY_FAILED"));
	// Query reference
	C4Network2RefClient RefClient;
	if (!RefClient.Init() ||
	    !RefClient.SetServer(address) ||
	    !RefClient.QueryReferences())
	{
		LogFatal(FormatString(strRefQueryFailed.c_str(), RefClient.GetError()).c_str());
		return false;
	}

	// We have to wait for the answer
	std::string message = FormatString(LoadResStr("IDS_NET_REFQUERY_QUERYMSG"), address);
	Log(message.c_str());

	// Set up wait dialog
	std::unique_ptr<C4GUI::MessageDialog> dialog;
	if (!C4Application::Instance().isEditor)
	{
		// create & show
		dialog = std::make_unique<C4GUI::MessageDialog>(message.c_str(), LoadResStr("IDS_NET_REFQUERY_QUERYTITLE"),
		                                C4GUI::MessageDialog::btnAbort, C4GUI::Ico_NetWait, C4GUI::MessageDialog::dsMedium);
		if (!dialog->Show(C4Application::Instance().pGUI, true))
		{
			return false;
		}
	}
	// Wait for response. The HTTP client only makes progress when the
	// scheduler executes it, so register it for the time of the query.
	C4Application::Instance().Add(&RefClient);
	while (RefClient.isBusy())
	{
		// Execute GUI
		if (!C4Application::Instance().ScheduleProcs(100)
		 || (dialog && dialog->IsAborted()))
		{
			C4Application::Instance().Remove(&RefClient);
			return false;
		}
	}
	C4Application::Instance().Remove(&RefClient);
	// Close dialog
	dialog.reset();

	// Error?
	if (!RefClient.isSuccess())
	{
		LogFatal(FormatString(strRefQueryFailed.c_str(), RefClient.GetError()).c_str());
		return false;
	}
	// Get references
	std::vector<std::unique_ptr<C4Network2Reference>> refs;
	if (!RefClient.GetReferences(refs) || refs.empty())
	{
		LogFatal(FormatString(strRefQueryFailed.c_str(), LoadResStr("IDS_NET_REFQUERY_NOREF")).c_str());
		return false;
	}
	// Connect to first reference
	return InitNetworkFromReference(*refs[0]);
}

bool C4Game::InitNetworkFromReferenceFile(const char *temp_filename)
{
	// We need winsock for address parsing
	WinSockHolder winsock;
	// Load reference from temp file + delete the temp file
	bool success = false;
	C4Network2Reference ref;
	if (std::optional<std::string> join_data = LoadFileToString(temp_filename))
	{
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(ref, "Reference"), *join_data);
		success = true;
	}
	EraseFile(temp_filename);
	if (!success)
	{
		return false;
	}
	return InitNetworkFromReference(ref);
}

bool C4Game::InitNetworkFromReference(const C4Network2Reference &reference)
{
	// Find host data
	C4Client *host_data = reference.Parameters.Clients.getClientByID(C4ClientIDHost);
	if (!host_data)
	{
		LogFatal(LoadResStr("IDS_NET_INVALIDREF"));
		return false;
	}
	// Save scenario title
	ScenarioTitle = reference.getTitle() ? reference.getTitle() : "";
	// Log
	LogF(LoadResStr("IDS_NET_JOINGAMEBY"), host_data->getName());
	// Init clients
	if (!Clients.Init())
	{
		return false;
	}
	// Connect
	if (C4Application::Instance().Network.InitClient(reference, false) != C4Network2::IR_Success)
	{
		LogFatal(FormatString(LoadResStr("IDS_NET_NOHOSTCON"), host_data->getName()).c_str());
		return false;
	}
	// init control
	if (!C4Application::Instance().Control.InitNetwork(Clients.getLocal()))
	{
		return false;
	}
	// init local player info list
	C4Application::Instance().Network.Players.Init();
	return true;
}

bool C4Game::InitNetworkHost()
{
	// Network not active?
	if (!NetworkActive)
	{
		// Clear client list
		if (!C4S.Head.Replay)
		{
			Clients.Init();
		}
		return true;
	}
	// network not active?
	if (C4S.Head.NetworkGame)
	{
		LogFatal(LoadResStr("IDS_NET_NODIRECTSTART"));
		return Clients.Init();
	}
	// replay?
	if (C4S.Head.Replay)
	{
		LogFatal(LoadResStr("IDS_PRC_NONETREPLAY"));
		return true;
	}
	// clear client list
	if (!Clients.Init())
	{
		return false;
	}
	// init network as host
	if (!C4Application::Instance().Network.InitHost(fLobby))
	{
		return false;
	}
	// init control
	if (!C4Application::Instance().Control.InitNetwork(Clients.getLocal()))
	{
		return false;
	}
	// init local player info list
	C4Application::Instance().Network.Players.Init();
	// allow connect
	C4Application::Instance().Network.AllowJoin(true);
	// do lobby (if desired)
	if (fLobby)
	{
		if (!C4Application::Instance().Network.DoLobby())
		{
			return false;
		}
	}
	else
	{
		// otherwise: start manually
		if (!C4Application::Instance().Network.Start())
		{
			return false;
		}
	}
	// ok
	return true;
}

bool C4Game::CheckObjectEnumeration()
{

	struct Check
	{
		int32_t maxNumber{0};
		Check() = default;
		// Check valid & maximum number & duplicate numbers
		bool that(C4Object* obj)
		{
			// Invalid number
			if (obj->Number < 1)
			{
				LogFatal(FormatString("Invalid object enumeration number (%d) of object %s (x=%d)", obj->Number, obj->id.ToString(), obj->GetX()).c_str());
				return false;
			}
			// Max
			if (obj->Number > maxNumber)
			{
				maxNumber = obj->Number;
			}
			// Duplicate
			for (C4Object *other : C4Game::Active().Objects)
			{
				if (other != obj)
				{
					if (obj->Number == other->Number)
					{
						LogFatal(FormatString("Duplicate object enumeration number %d (%s and %s)", other->Number, obj->GetName(), other->GetName()).c_str());
						return false;
					}
				}
			}
			for (C4Object *inactive : C4Game::Active().Objects.InactiveObjects)
			{
				if (inactive != obj)
				{
					if (obj->Number == inactive->Number)
					{
						LogFatal(FormatString("Duplicate object enumeration number %d (%s and %s(i))", inactive->Number, obj->GetName(), inactive->GetName()).c_str());
						return false;
					}
				}
			}
			return true;
		}
	};

	Check check;
	for (C4Object *obj : Objects)
	{
		if (!check.that(obj))
		{
			return false;
		}
	}

	for (C4Object *obj : Objects.InactiveObjects)
	{
		if (!check.that(obj))
		{
			return false;
		}
	}

	// Adjust enumeration index
	C4PropListNumbered::SetEnumerationIndex(check.maxNumber);
	// Done
	return true;
}

void C4Game::InitValueOverloads()
{
	C4ID overload_id;
	C4Def *def;
	// set new values
	for (int32_t i = 0; (overload_id = C4S.Game.Realism.ValueOverloads.GetID(i)); i++)
	{
		if ((def = Definitions.ID2Def(overload_id)))
		{
			def->Value = C4S.Game.Realism.ValueOverloads.GetIDCount(overload_id);
		}
	}
}

void C4Game::InitEnvironment()
{
	// Place environment objects
	C4ID id;
	int32_t amount;
	for (int32_t index = 0; (id = C4S.Environment.Objects.GetID(index, &amount)); index++)
	{
		for (int32_t placed = 0; placed < amount; placed++)
		{
			CreateObject(id, nullptr);
		}
	}
}

void C4Game::InitRules()
{
	// Place rule objects
	C4ID id;
	int32_t amount;
	for (int32_t index = 0; (id = Parameters.Rules.GetID(index, &amount)); index++)
	{
		for (int32_t placed = 0; placed < std::max<int32_t>(amount, 1); placed++)
		{
			CreateObject(id, nullptr);
		}
	}
}

void C4Game::InitGoals()
{
	// Place goal objects
	C4ID id;
	int32_t amount;
	for (int32_t index = 0; (id = Parameters.Goals.GetID(index, &amount)); index++)
	{
		for (int32_t placed = 0; placed < amount; placed++)
		{
			CreateObject(id, nullptr);
		}
	}
}

void C4Game::SetInitProgress(float to_progress)
{
	// set new progress
	InitProgress = int32_t(to_progress);
	// if progress is more than one percent, display it
	if (InitProgress > LastInitProgress)
	{
		LastInitProgress = InitProgress;
		C4Application::Instance().GraphicsSystem.MessageBoard->LogNotify();
	}
	// Cheap hack to get the Console window updated while loading
	// (unless game is running, i.e. section change - section change would be quick and timer execution can mess with things unpredictably,
	//  or during pre-lobby init where the startup menu is still open and must not receive re-entrant input)
	if (!IsRunning && !PreLobbyInit)
	{
		C4Application::Instance().FlushMessages();
#ifdef WITH_QT_EDITOR
		C4Application::Instance().ProcessQtEvents();
#endif
	}
}

void C4Game::OnResolutionChanged(unsigned int res_x, unsigned int res_y)
{
	// update anything that's dependant on screen resolution
	C4Application::Instance().pGUI->SetPixelBounds(C4Rect(0, 0, res_x, res_y), C4Application::Instance().GetUIScale());
	if (C4Application::Instance().FullScreen.Active)
	{
		InitFullscreenComponents(!!IsRunning);
	}
	// note that this may fail if the gfx groups are closed already (runtime resolution change)
	// doesn't matter; old gfx are kept in this case
	C4Application::Instance().GraphicsResource.ReloadResolutionDependantFiles();
	C4Application::Instance().Viewports.RecalculateViewports();
}

void C4Game::OnKeyboardLayoutChanged()
{
	// Layout changed: Re-resolve keys
	PlayerControlDefaultAssignmentSets.ResolveRefs(&PlayerControlDefs);
	PlayerControlUserAssignmentSets.ResolveRefs(&PlayerControlDefs);
}

bool C4Game::CreateSectionFromTempFile(const char *section_name, const char *temp_filename)
{
	// Remove existing (temp) section of same name (newest first)
	auto existing_rit = std::find_if(ScenarioSections.rbegin(), ScenarioSections.rend(),
		[section_name](const auto &sect) { return SEqualNoCase(sect->name.c_str(), section_name); });
	bool deleted_current_section = false;
	if (existing_rit != ScenarioSections.rend())
	{
		auto existing_it = std::next(existing_rit).base();
		C4ScenarioSection *existing_section = existing_it->get();
		deleted_current_section = (existing_section == pCurrentScenarioSection);
		if (deleted_current_section)
		{
			pCurrentScenarioSection = nullptr;
			pScenarioObjectsScript = nullptr;
		}
		delete existing_section->pObjectScripts;
		ScenarioSections.erase(existing_it);
	}
	// Create new (temp) section
	auto new_section = std::make_unique<C4ScenarioSection>(section_name);
	if (!new_section->ScenarioLoad(temp_filename, true))
	{
		return false;
	}
	C4ScenarioSection *new_section_ptr = new_section.get();
	ScenarioSections.push_back(std::move(new_section));
	// Re-Link current section into newly created section
	if (deleted_current_section)
	{
		pCurrentScenarioSection = new_section_ptr;
		pScenarioObjectsScript = new_section_ptr->pObjectScripts;
	}
	// Link new Objects.c (or re-link because old Objects.c was removed)
	ReLinkScriptEngine();
	return true;
}

bool C4Game::LoadScenarioSection(const char *section_name, uint32_t flags)
{
	// note on scenario section saving:
	// if a scenario section overwrites a value that had used the default values in the main scenario section,
	// returning to the main section with an unsaved landscape (and thus an unsaved scenario core),
	// would leave those values in the altered state of the previous section
	// scenario designers should regard this and always define any values, that are defined in subsections as well
	C4Group group;
	C4Group *section_group;
	// if current section was the loaded section (maybe main, but need not for resumed savegames)
	if (!pCurrentScenarioSection)
	{
		if (CurrentScenarioSection.empty())
		{
			CurrentScenarioSection = C4ScenSect_Main;
		}
		ScenarioSections.push_back(std::make_unique<C4ScenarioSection>(CurrentScenarioSection.c_str()));
		pCurrentScenarioSection = ScenarioSections.back().get();
		pCurrentScenarioSection->pObjectScripts = C4Game::Active().pScenarioObjectsScript;
	}
	// find section to load (newest first)
	C4ScenarioSection *section_to_load = nullptr;
	for (auto it = ScenarioSections.rbegin(); it != ScenarioSections.rend(); ++it)
	{
		if (SEqualNoCase((*it)->name.c_str(), section_name))
		{
			section_to_load = it->get();
			break;
		}
	}
	if (!section_to_load)
	{
		DebugLogF("LoadScenarioSection: scenario section %s not found!", section_name);
		return false;
	}
	// save current section state
	if (section_to_load != pCurrentScenarioSection && (flags & (C4S_SAVE_LANDSCAPE | C4S_SAVE_OBJECTS)))
	{
		// ensure that the section file does point to temp store
		if (!pCurrentScenarioSection->EnsureTempStore(!(flags & C4S_SAVE_LANDSCAPE), !(flags & C4S_SAVE_OBJECTS)))
		{
			DebugLogF("LoadScenarioSection(%s): could not extract section files of current section %s", section_name, pCurrentScenarioSection->name.c_str());
			return false;
		}
		// open current group
		if (!(section_group = pCurrentScenarioSection->GetGroupfile(group)))
		{
			DebugLog("LoadScenarioSection: error opening current group file");
			return false;
		}
		// store landscape, if desired (w/o material enumeration - that's assumed to stay consistent during the game)
		if (flags & C4S_SAVE_LANDSCAPE)
		{
			// storing the landscape implies storing the scenario core
			// otherwise, the ExactLandscape-flag would be lost
			// maybe imply exact landscapes by the existance of Landscape.png-files?
			C4Scenario scenario = C4S;
			scenario.SetExactLandscape();
			if (!scenario.Save(*section_group, true))
			{
				DebugLog("LoadScenarioSection: Error saving C4S");
				return false;
			}
			// landscape
			{
				C4DebugRecOff DBGRECOFF;
				if (!Landscape.Save(*section_group))
				{
					DebugLog("LoadScenarioSection: Error saving Landscape");
					return false;
				}
			}
			// PXS
			if (!PXS.Save(*section_group))
			{
				DebugLog("LoadScenarioSection: Error saving PXS");
				return false;
			}
			// MassMover (create copy, may not modify running data)
			C4MassMoverSet MassMoverSet;
			MassMoverSet.Copy(MassMover);
			if (!MassMoverSet.Save(*section_group))
			{
				DebugLog("LoadScenarioSection: Error saving MassMover");
				return false;
			}
		}
		// store objects
		if (flags & C4S_SAVE_OBJECTS)
		{
			C4ValueNumbers numbers;
			// objects: do not save info objects or inactive objects
			if (!SaveData(*section_group, true, false, false, &numbers))
			{
				DebugLog("LoadScenarioSection: Error saving objects");
				return false;
			}
		}
		// close current group
		if (group.IsOpen())
		{
			group.Close();
		}
		// mark modified
		pCurrentScenarioSection->fModified = true;
	}
	// open section group
	if (!(section_group = section_to_load->GetGroupfile(group)))
	{
		DebugLog("LoadScenarioSection: error opening group file");
		return false;
	}
	// remove all objects
	// do correct removal calls, because this will stop fire sounds, etc.
	for (C4Object *obj : Objects)
	{
		obj->AssignRemoval();
	}
	for (C4Object *obj : Objects)
	{
		if (obj->Status)
		{
			DebugLogF("LoadScenarioSection: WARNING: Object %d created in destruction process!", (int) obj->Number);
			ClearPointers(obj);
		}
	}
	// Final removal in case objects got recreated
	// Also kill inactive objects if scenario is reinitialized
	DeleteObjects(!!(flags & C4S_REINIT_SCENARIO));
	// remove global effects
	if (C4AulScriptEngine::Active().pGlobalEffects && !(flags & C4S_KEEP_EFFECTS))
	{
		C4AulScriptEngine::Active().pGlobalEffects->ClearAll(C4FxCall_RemoveClear);
		// scenario section call might have been done from a global effect
		// rely on dead effect removal for actually removing the effects; do not clear the array here!
	}
	if (C4AulScriptEngine::Active().GameScript.pScenarioEffects && !(flags & C4S_KEEP_EFFECTS))
	{
		C4AulScriptEngine::Active().GameScript.pScenarioEffects->ClearAll(C4FxCall_RemoveClear);
	}
	// del particles as well
	Particles.ClearAllParticles();
	// clear transfer zones
	TransferZones.Clear();
	// backup old sky
	std::string old_sky = C4S.Landscape.SkyDef;
	// do not warn on ignored values in main section
	// they are caused because not all parts of scenario core are compiled on section change
	bool is_main_section = EqualsNoCase(section_to_load->name, C4ScenSect_Main);
	// overload scenario values (fails if no scenario core is present; that's OK)
	C4S.Load(*section_group, true, is_main_section);
	// determine whether a new sky has to be loaded
	bool should_load_new_sky = !EqualsNoCase(old_sky, C4S.Landscape.SkyDef) || section_group->FindEntry(C4CFN_Sky ".*");
	// set new Objects.c source
	C4Game::Active().pScenarioObjectsScript = section_to_load->pObjectScripts;
	// remove reference to FoW from viewports, so that we can safely
	// reload the landscape and its FoW.
	C4Application::Instance().Viewports.DisableFoW();
	// landscape initialization resets the RNG
	// set a new seed here to get new dynamic landscapes
	// TODO: add an option to disable this?
	RandomSeed = Random(2147483647);
	FixRandom(RandomSeed);
	// re-init game in new section
	C4ValueNumbers numbers;
	if (!InitGame(*section_group, (flags & C4S_REINIT_SCENARIO) ? IM_ReInit : IM_Section, should_load_new_sky, &numbers))
	{
		DebugLog("LoadScenarioSection: Error reiniting game");
		C4Application::Instance().Viewports.EnableFoW();
		return false;
	}
	// restore shelved proplists in case loading failed
	C4PropListNumbered::UnshelveNumberedPropLists();
	// set new current section
	pCurrentScenarioSection = section_to_load;
	CurrentScenarioSection = pCurrentScenarioSection->name;
	// Final init on game re-init (doing mostly player initialization)
	if (flags & C4S_REINIT_SCENARIO)
	{
		InitGameFinal(IM_ReInit);
		// Extra InitializePlayers callback on the already-joined players to start intros, etc.
		// (unless the call is still pending - can happen if section is loaded during player join)
		if (C4Game::Active().InitialPlayersJoined && Players.GetCount())
		{
			C4Game::Active().GRBroadcast(PSF_InitializePlayers);
		}
	}
	// resize viewports, and enable lighting again
	C4Application::Instance().Viewports.RecalculateViewports();
	C4Application::Instance().Viewports.EnableFoW();
	// done, success
	return true;
}

bool C4Game::ToggleDebugMode()
{
	// debug mode not allowed
	if (!Parameters.AllowDebug && !DebugMode)
	{
		C4Application::Instance().GraphicsSystem.FlashMessage(LoadResStr("IDS_MSG_DEBUGMODENOTALLOWED"));
		return false;
	}
	DebugMode = !DebugMode;
	if (!DebugMode)
	{
		C4Application::Instance().GraphicsSystem.DeactivateDebugOutput();
	}
	C4Application::Instance().GraphicsSystem.FlashMessageOnOff(LoadResStr("IDS_CTL_DEBUGMODE"), DebugMode);
	return true;
}

bool C4Game::ActivateMenu(const char *command)
{
	// no new menu during round evaluation
	if (C4GameOverDlg::IsShown())
	{
		return false;
	}
	// forward to primary player
	C4Player *player = Players.GetLocalByIndex(0);
	if (!player)
	{
		return false;
	}
	player->Menu.ActivateCommand(player->Number, command);
	return true;
}

bool C4Game::ToggleChart()
{
	C4ChartDialog::Toggle();
	return true;
}

void C4Game::Abort(bool approval_given)
{
	// league needs approval
	if (C4Application::Instance().Network.isEnabled() && Parameters.isLeague() && !approval_given)
	{
		if (C4Application::Instance().Control.isCtrlHost() && !C4Game::Active().GameOver)
		{
			C4Application::Instance().Network.Vote(VT_Cancel);
			return;
		}
		if (!C4Application::Instance().Control.isCtrlHost() && !C4Game::Active().GameOver && Players.GetLocalByIndex(0))
		{
			C4Application::Instance().Network.Vote(VT_Kick, true, C4Application::Instance().Control.ClientID());
			return;
		}
	}
	if (EvaluateOnAbort)
	{
		// Scenario forces evaluation. This is intended for scenarios that
		// always save progress in the players, such as Tower of Despair.
		Evaluate();
	}
	// hard-abort: eval league and quit
	// manually evaluate league
	Players.RemoveLocal(true, true);
	Players.RemoveAtRemoteClient(true, true);
	// normal quit
	C4Application::Instance().QuitGame();
}

static const std::unordered_map<std::string, C4GUI::Icons> str_to_icon =
{
	{ "Locked",      C4GUI::Ico_Ex_LockedFrontal },
	{ "League",      C4GUI::Ico_Ex_League        },
	{ "GameRunning", C4GUI::Ico_GameRunning      },
	{ "Lobby",       C4GUI::Ico_Lobby            },
	{ "RuntimeJoin", C4GUI::Ico_RuntimeJoin      },

	{ "A",             C4GUI::Ico_Controller_A             },
	{ "B",             C4GUI::Ico_Controller_B             },
	{ "X",             C4GUI::Ico_Controller_X             },
	{ "Y",             C4GUI::Ico_Controller_Y             },
	{ "Back",          C4GUI::Ico_Controller_Back          },
	{ "Start",         C4GUI::Ico_Controller_Start         },
	{ "Dpad",          C4GUI::Ico_Controller_Dpad          },
	{ "DpadLeft",      C4GUI::Ico_Controller_DpadLeft      },
	{ "DpadRight",     C4GUI::Ico_Controller_DpadRight     },
	{ "DpadDown",      C4GUI::Ico_Controller_DpadDown      },
	{ "DpadUp",        C4GUI::Ico_Controller_DpadUp        },
	{ "LeftShoulder",  C4GUI::Ico_Controller_LeftShoulder  },
	{ "RightShoulder", C4GUI::Ico_Controller_RightShoulder },
	{ "LeftTrigger",   C4GUI::Ico_Controller_LeftTrigger   },
	{ "RightTrigger",  C4GUI::Ico_Controller_RightTrigger  },
	{ "LeftStick",     C4GUI::Ico_Controller_LeftStick     },
	{ "RightStick",    C4GUI::Ico_Controller_RightStick    },
};

bool GetTextSpecFacet(const char* spec, C4Facet& facet)
{
	// safety
	assert(spec && *spec);
	if (!spec)
	{
		return false;
	}
	// Special icon?
	if (SEqual2(spec, "@Ico:"))
	{
		spec += 5;
		auto it = str_to_icon.find(spec);
		if (it != str_to_icon.end())
		{
			facet = C4GUI::Icon::GetIconFacet(it->second);
			return true;
		}
	}

	return false;
}

bool C4Game::DrawTextSpecImage(C4Facet &target, const char *spec, C4DrawTransform* transform, uint32_t color)
{
	// safety
	assert(spec && *spec);
	if (!spec)
	{
		return false;
	}

	C4Facet source;
	if (GetTextSpecFacet(spec, source))
	{
		source.DrawXT(target.Surface, target.X, target.Y, target.Wdt, target.Hgt, 0, 0, transform);
		return true;
	}
	else
	{
		C4Def *def = C4Id2Def(C4ID(spec));
		if (!def)
		{
			return false;
		}

		def->Draw(target, false, color, nullptr, 0, 0, transform);
		return true;
	}
}

float C4Game::GetTextSpecImageAspect(const char* spec)
{
	// safety
	assert(spec && *spec);
	if (!spec)
	{
		return -1.0f;
	}

	C4Facet source;
	if (GetTextSpecFacet(spec, source))
	{
		return static_cast<float>(source.Wdt) / static_cast<float>(source.Hgt);
	}
	else
	{
		C4Def *def = C4Id2Def(C4ID(spec));
		if (!def)
		{
			return -1.0f;
		}

		C4DefGraphics* gfx = &def->Graphics;
		if (gfx->Type == C4DefGraphics::TYPE_Bitmap)
		{
			return static_cast<float>(def->PictureRect.Wdt) / static_cast<float>(def->PictureRect.Hgt);
		}
		else if (gfx->Type == C4DefGraphics::TYPE_Mesh)
		{
			const StdMesh& mesh = *gfx->Mesh;
			const StdMeshBox& box = mesh.GetBoundingBox();
			return (box.x2 - box.x1) / (box.y2 - box.y1);
		}

		return -1.0f;
	}
}

bool C4Game::DrawPropListSpecImage(C4Facet &target, C4PropList *spec)
{
	// safety
	assert(spec);
	if (!spec)
	{
		return false;
	}

	// get source definition
	C4PropList *source_def_proplist = spec->GetPropertyPropList(P_Source);
	if (!source_def_proplist)
	{
		return false;
	}
	C4Def *source_def = source_def_proplist->GetDef();
	if (!source_def)
	{
		return false;
	}

	// get custom color
	uint32_t color = (uint32_t)spec->GetPropertyInt(P_Color);

	C4String *source_name = spec->GetPropertyStr(P_Name);
	if (!source_name)
	{
		// Base graphics
		source_def->Draw(target, false, color);
	}
	else
	{
		// Alternative named graphics
		C4DefGraphics *source_graphics = source_def->Graphics.Get(source_name->GetCStr());
		if (!source_graphics)
		{
			return false;
		}
		source_graphics->Draw(target, color, nullptr, 0, 0, nullptr);
	}
	return true;
}

bool C4Game::SpeedUp()
{
	// As these functions work stepwise, there's the old maximum speed of 50.
	// Use /fast to set to even higher speeds.
	FrameSkip = Clamp<int32_t>(FrameSkip + 1, 1, 50);
	FullSpeed = true;
	C4Application::Instance().GraphicsSystem.FlashMessage(FormatString(LoadResStr("IDS_MSG_SPEED"), FrameSkip).c_str());
	return true;
}

bool C4Game::SlowDown()
{
	FrameSkip = Clamp<int32_t>(FrameSkip - 1, 1, 50);
	if (FrameSkip == 1)
	{
		FullSpeed = false;
	}
	C4Application::Instance().GraphicsSystem.FlashMessage(FormatString(LoadResStr("IDS_MSG_SPEED"), FrameSkip).c_str());
	return true;
}

bool C4Game::ToggleChat()
{
	return C4ChatDlg::ToggleChat();
}

C4Value C4Game::GRBroadcast(const char *function, C4AulParSet *pars, bool pass_error, bool reject_test)
{
	std::string func{ function };
	if (func[0] != '~')
	{
		func.insert(0, 1, '~');
	}

	// call objects first - scenario script might overwrite hostility, etc...
	C4Value result = Objects.GRBroadcast(func.c_str(), pars, pass_error, reject_test);
	// rejection tests abort on first nonzero result
	if (reject_test && !!result)
	{
		return result;
	}
	// scenario script call
	return C4AulScriptEngine::Active().GameScript.Call(func.c_str(), pars, pass_error);
}

void C4Game::SetDefaultGamma()
{
	// Skip this if graphics haven't been initialized yet (happens when
	// we bail during initialization)
	if (!C4Application::Instance().pDraw) return;
	// Default gamma
	C4Application::Instance().pDraw->ResetGamma();
	C4Application::Instance().pDraw->SetGamma(float(C4Config::Active().Graphics.Gamma) / 100.0,
					float(C4Config::Active().Graphics.Gamma) / 100.0,
					float(C4Config::Active().Graphics.Gamma) / 100.0,
					C4MaxGammaUserRamps);
}

void C4Game::SetGlobalSoundModifier(C4PropList *new_modifier)
{
	// set in prop list (for savegames) and in sound system::
	C4SoundModifier *mod;
	if (new_modifier)
	{
		GlobalSoundModifier.SetPropList(new_modifier);
		mod = C4Application::Instance().SoundSystem.Modifiers.Get(new_modifier, true);
	}
	else
	{
		GlobalSoundModifier.Set0();
		mod = nullptr;
	}
	C4Application::Instance().SoundSystem.Modifiers.SetGlobalModifier(mod, NO_OWNER);
}

C4String *C4Game::GetTranslatedString(const C4Value &input_string, C4Value *selected_language, bool fail_silently) const
{
	// Resolve a localized string
	// If a string is passed, just return it
	// If a proplist like { DE="Hallo, Welt!", US="Hello, world!" } is passed, return the string matching the selected language
	// Nothing?
	if (input_string.GetType() == C4V_Nil)
	{
		return nullptr;
	}
	// Non-localized string?
	if (input_string.GetType() == C4V_String)
	{
		return input_string._getStr();
	}
	// Invalid type for this function?
	C4PropList *proplist = input_string._getPropList();
	if (!proplist || proplist->GetPropertyStr(P_Function) != &C4StringTable::Active().P[P_Translate])
	{
		if (fail_silently)
		{
			return nullptr;
		}
		else
		{
			throw C4AulExecError(FormatString("Invalid value for translation: %s", input_string.GetDataString().c_str()).c_str());
		}
	}
	// This is a proplist. Resolve the language as the key.
	for (int32_t lang_index = 0; std::optional<std::string_view> lang_section = GetSection(C4Config::Active().General.LanguageEx, lang_index, ','); ++lang_index)
	{
		std::string lang_code(lang_section->substr(0, 2));
		C4String *lang_string = C4StringTable::Active().FindString(lang_code.c_str());
		if (lang_string) // If the string is not found, it cannot be the key in a prop list
		{
			C4Value localized_string_val;
			if (proplist->GetPropertyByS(lang_string, &localized_string_val))
			{
				C4String *localized_string = localized_string_val.getStr();
				if (localized_string)
				{
					// Found it!
					if (selected_language)
					{
						selected_language->SetString(lang_string);
					}
					return localized_string;
				}
			}
		}
	}
	// No language matched. Just use any property and assume it's a language key.
	for (C4String *lang_string : proplist->GetSortedLocalProperties(false))
	{
		C4Value localized_string_val;
		if (proplist->GetPropertyByS(lang_string, &localized_string_val))
		{
			C4String *localized_string = localized_string_val.getStr();
			if (localized_string)
			{
				// Found it!
				if (selected_language)
				{
					selected_language->SetString(lang_string);
				}
				return localized_string;
			}
		}
	}
	// No string properties. There's no localized information to be found.
	return nullptr;
}

C4PropList *C4Game::AllocateTranslatedString()
{
	C4PropListScript *value_proplist = new C4PropListScript();
	value_proplist->SetProperty(P_Function, C4VString(&C4StringTable::Active().P[P_Translate]));
	return value_proplist;
}
