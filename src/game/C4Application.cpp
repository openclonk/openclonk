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

/* Main class to initialize configuration and execute the game */

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "config/C4Reloc.h"
#include "c4group/C4Language.h"
#ifdef OC_PLATFORM_WEB
#include <emscripten.h>
#endif
#include "C4ForbidLibraryCompilation.h"
#include "game/C4Application.h"
#include "game/C4DebugControl.h"

#include "C4Version.h"
#include "c4group/C4PackCache.h"
#include "control/C4Control.h"
#include "control/C4GameControl.h"
#include "control/C4GameSave.h"
#include "editor/C4Console.h"
#include "game/C4FullScreen.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Viewport.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4Surface.h"
#include "graphics/StdPNG.h"
#include "gui/C4GameLobby.h"
#include "gui/C4GfxErrorDlg.h"
#include "gui/C4Gui.h"
#include "gui/C4KeyboardInput.h"
#include "gui/C4MessageInput.h"
#include "gui/C4MouseControl.h"
#ifdef _WIN32
#include "gui/C4UpdateDlg.h"
#include <mmsystem.h>
#endif
#include "gui/C4Startup.h"
#include "landscape/C4Particles.h"
#include "network/C4Network2.h"
#include "network/C4Network2IRC.h"
#include "platform/C4GamePadCon.h"
#include "script/C4AulExec.h"
#include "C4Licenses.h"

#include <fstream>
#include <getopt.h>
#include <sstream>

namespace {
int g_quit_on_gameover = 0;
int g_start_paused = 0;
std::vector<std::string> g_pending_screen_captures;
std::vector<std::string> g_pending_world_captures;
std::vector<C4Application::DebugAction> g_deferred_render_actions;

void FlushUnfulfilledDebugCaptures()
{
	for (const auto &path : g_pending_screen_captures)
		LogF("ERROR: OCDEBUG_CAPTURE: mode=screen ok=0 reason=not-rendered path=%s", path.c_str());
	g_pending_screen_captures.clear();
	for (const auto &path : g_pending_world_captures)
		LogF("ERROR: OCDEBUG_CAPTURE: mode=world ok=0 reason=not-rendered path=%s", path.c_str());
	g_pending_world_captures.clear();
	g_deferred_render_actions.clear();
}
}

const std::string C4Application::Revision{ C4REVISION };

C4Application::C4Application():
		pStrings(std::make_unique<C4StringTable>()),
		pScriptEngine(std::make_unique<C4AulScriptEngine>()),
		pTexMgr(std::make_unique<C4TexMgr>()),
		pGraphicsResource(std::make_unique<C4GraphicsResource>()),
		pViewports(std::make_unique<C4ViewportList>()),
		pGraphicsSystem(std::make_unique<C4GraphicsSystem>()),
		pConsole(std::make_unique<C4Console>()),
		pFullScreen(std::make_unique<C4FullScreen>()),
		pControl(std::make_unique<C4GameControl>()),
		pNetwork(std::make_unique<C4Network2>()),
		pIRCClient(std::make_unique<C4Network2IRCClient>()),
		OwnedGUI(std::make_unique<C4GUI::Screen>()),
		Strings(*pStrings),
		ScriptEngine(*pScriptEngine),
		TexMgr(*pTexMgr),
		GraphicsResource(*pGraphicsResource),
		Viewports(*pViewports),
		GraphicsSystem(*pGraphicsSystem),
		Console(*pConsole),
		FullScreen(*pFullScreen),
		Control(*pControl),
		Network(*pNetwork),
		pGUI(OwnedGUI.get()),
		IRCClient(*pIRCClient),
		pGame(std::make_unique<C4Game>()),
		Game(*pGame)
{
}

C4Application::~C4Application()
{
	pGame.reset();
	pNetwork.reset();
	pIRCClient.reset();
	pControl.reset();
	pGUI = nullptr;
	OwnedGUI.reset();
	pGraphicsSystem.reset();
	pViewports.reset();
	ClearDraw();
	pWindow = nullptr;
	pFullScreen.reset();
	pConsole.reset();
	// clear gamepad
	pGamePadControl.reset();
	// Close log
	CloseLog();
}

void C4Application::SetDraw(std::unique_ptr<C4Draw> draw, CStdGL *gl)
{
	OwnedDraw = std::move(draw);
	pDraw = OwnedDraw.get();
	pGL = gl;
}

void C4Application::ClearDraw()
{
	auto draw = std::move(OwnedDraw);
	draw.reset();
	pGL = nullptr;
	pDraw = nullptr;
}

bool C4Application::DoInit(int argc, char * argv[])
{
	assert(AppState == C4AS_None);
	// Config overwrite by parameter
	std::optional<std::string> sConfigFilename;
	for (int32_t iPar=0; iPar < argc; iPar++)
		if (SEqual2NoCase(argv[iPar], "--config="))
			sConfigFilename = argv[iPar] + 9;
	// Config check
	C4Config::Active().Init();
	C4Config::Active().Load(sConfigFilename ? sConfigFilename->c_str() : nullptr);
	C4Config::Active().Save();
	// sometimes, the configuration can become corrupted due to loading errors or w/e
	// check this and reset defaults if necessary
	if (C4Config::Active().IsCorrupted())
	{
		if (sConfigFilename)
		{
			// custom config corrupted: Fail
			Log("ERROR: Custom configuration corrupted - program abort!\n");
			return false;
		}
		else
		{
			// default config corrupted: Restore default
			Log("Warning: Configuration corrupted - restoring default!\n");
			C4Config::Active().Default();
			C4Config::Active().Save();
			C4Config::Active().Load();
		}
	}
	// Open log
	OpenLog();

	// Engine header message
	Log(C4ENGINECAPTION);
	LogF("Version: %s %s (%s - %s)", C4VERSION, C4_OS, GetRevision(), C4REVISION_TS);
	LogF(R"(ExePath: "%s")", C4Config::Active().General.ExePath.c_str());
	LogF(R"(SystemDataPath: "%s")", C4Config::Active().General.SystemDataPath.c_str());
	LogF(R"(UserDataPath: "%s")", C4Config::Active().General.UserDataPath.c_str());

	// Init C4Group
	C4Group_SetProcessCallback(&ProcessCallback);
	C4Group_SetTempPath(C4Config::Active().General.TempPath.c_str());
	C4Group_SetSortList(C4CFN_FLS);

	// Cleanup temp folders left behind
	C4Config::Active().CleanupTempUpdateFolder();

	// Initialize game data paths
	Reloc.Init();

	// init system group
	if (!Reloc.Open(SystemGroup, C4CFN_System))
	{
		// Error opening system group - no LogFatal, because it needs language table.
		// This will *not* use the FatalErrors stack, but this will cause the game
		// to instantly halt, anyway.
		const char *szMessage = "Error opening system group file (System.ocg)!";
		Log(szMessage);
		// Fatal error, game cannot start - have player notice
		MessageDialog(szMessage);
		return false;
	}
	// Parse command line
	ParseCommandLine(argc, argv);
#ifdef OC_PLATFORM_WEB
	isEditor = false;
	C4Game::Active().NetworkActive = false;
	C4Game::Active().DirectJoinAddress[0] = 0;
	C4Config::Active().Graphics.Windowed = 1;
#endif

	// Pre-initialize OpenAL device/context asynchronously so it overlaps with SDL/GL/shader init
#ifndef USE_CONSOLE
	if (!fQuitMsgReceived)
		MusicSystem.StartAsyncInitMOD();
#endif

	// Open additional logs that depend on command line
	OpenExtraLogs();

	// Init external language packs
	Languages.Init(Reloc);
	// Load language string table
	if (!Languages.LoadLanguage(C4Config::Active().General.LanguageEx.c_str()))
		// No language table was loaded - bad luck...
		if (!Languages.HasStringTable())
			Log("WARNING: No language string table loaded!");

#if defined(WIN32) && defined(WITH_AUTOMATIC_UPDATE)
	// Windows: handle incoming updates directly, even before starting up the gui
	//          because updates will be applied in the console anyway.
	if (!C4Application::Instance().IncomingUpdate.empty())
		if (C4UpdateDlg::ApplyUpdate(C4Application::Instance().IncomingUpdate.c_str(), false, nullptr))
			return true;
#endif

	// Fixup resolution
	if (!C4Config::Active().Graphics.Windowed)
		ApplyResolutionConstraints();

	// activate
	Active=true;

	// Init carrier window
	if (!isEditor)
	{
		if (!(pWindow = FullScreen.Init(this)))
			{ Clear(); ShowGfxErrorDialog(); return false; }
	}
	else
	{
		if (!(pWindow = Console.Init(this)))
			{ Clear(); return false; }
	}

	// init timers (needs window)
	pGameTimer = std::make_unique<C4ApplicationGameTimer>();
	Add(pGameTimer.get());
	if (Unthrottled) SetGameTickDelay(0);

	// Initialize OpenGL
	bool success = DDrawInit(this, GetConfigWidth(), GetConfigHeight(), C4Config::Active().Graphics.Monitor);
	if (!success) { LogFatal(LoadResStr("IDS_ERR_DDRAW")); Clear(); ShowGfxErrorDialog(); return false; }

	if (!isEditor)
	{
		if (!SetVideoMode(C4Application::Instance().GetConfigWidth(), C4Application::Instance().GetConfigHeight(), C4Config::Active().Graphics.RefreshRate, C4Config::Active().Graphics.Monitor, !C4Config::Active().Graphics.Windowed))
			pWindow->SetSize(C4Config::Active().Graphics.WindowX, C4Config::Active().Graphics.WindowY);
		// Wait for the window to reach its final size (on macOS, the fullscreen transition runs
		// asynchronously) and apply it before anything is drawn. Frames drawn for an intermediate
		// size would be shown scaled during the transition. This also sets up the surface size if
		// SetVideoMode failed.
		SyncVideoMode();
	}

	// Initialize gamepad
	if (!pGamePadControl && C4Config::Active().General.GamepadEnabled)
		pGamePadControl = std::make_unique<C4GamePadControl>();

	if (C4DebugControl::Get().HasEndpoint() && !C4DebugControl::Get().Start())
	{
		Clear();
		return false;
	}

	AppState = C4AS_PreInit;

	return true;
}

void C4Application::ClearCommandLine()
{
	C4Game::Active().PlayerFilenames.clear();
}

void C4Application::ParseCommandLine(int argc, char * argv[])
{
	argv0 = argv[0];
	std::string CmdLine("Command line:");
	for(int i = 0; i < argc; ++i) {
		CmdLine += " ";
		CmdLine += argv[i];
	}
	Log(CmdLine.c_str());

	ClearCommandLine();
	C4Game::Active().NetworkActive = false;
	isEditor = 2;
	int c;
	while (true)
	{

		static struct option long_options[] =
		{
			// option, w/ argument?, set directly, set to...
			{"editor", no_argument, &isEditor, 1},
			{"fullscreen", no_argument, &isEditor, 0},
			{"debugwait", no_argument, &C4Game::Active().DebugWait, 1},
			{"unthrottled", no_argument, &Unthrottled, 1},
			{"seed", required_argument, nullptr, 0},
			{"capture-frames", required_argument, nullptr, 0},
			{"capture-interval", required_argument, nullptr, 0},
			{"capture-mode", required_argument, nullptr, 0},
			{"capture-at-frames", required_argument, nullptr, 0},
			{"debug-actions", required_argument, nullptr, 0},
			{"control-socket", required_argument, nullptr, 0},
			{"quit-after-frames", required_argument, nullptr, 0},
			{"quit-on-gameover", no_argument, &g_quit_on_gameover, 1},
			{"start-paused", no_argument, &g_start_paused, 1},
			{"hidden-window", no_argument, nullptr, 0},
			{"save-at-frame", required_argument, nullptr, 0},
			{"update", no_argument, &CheckForUpdates, 1},
			{"noruntimejoin", no_argument, &C4Config::Active().Network.NoRuntimeJoin, 1},
			{"runtimejoin", no_argument, &C4Config::Active().Network.NoRuntimeJoin, 0},
			{"noleague", no_argument, &C4Config::Active().Network.LeagueServerSignUp, 0},
			{"league", no_argument, &C4Config::Active().Network.LeagueServerSignUp, 1},
			{"nosignup", no_argument, &C4Config::Active().Network.MasterServerSignUp, 0},
			{"signup", no_argument, &C4Config::Active().Network.MasterServerSignUp, 1},
			
			{"debugrecread", required_argument, nullptr, 'K'},
			{"debugrecwrite", required_argument, nullptr, 'w'},

			{"client", required_argument, nullptr, 'c'},
			{"host", no_argument, nullptr, 'h'},
			{"debughost", required_argument, nullptr, 'H'},
			{"debugpass", required_argument, nullptr, 'P'},
			{"debug", required_argument, nullptr, 'D'},
			{"data", required_argument, nullptr, 'd'},
			{"startup", required_argument, nullptr, 's'},
			{"stream", required_argument, nullptr, 'e'},
			{"recdump", required_argument, nullptr, 'R'},
			{"comment", required_argument, nullptr, 'm'},
			{"pass", required_argument, nullptr, 'p'},
			{"udpport", required_argument, nullptr, 'u'},
			{"tcpport", required_argument, nullptr, 't'},
			{"join", required_argument, nullptr, 'j'},
			{"language", required_argument, nullptr, 'L'},
			{"scenpar", required_argument, nullptr, 'S'},

			{"observe", no_argument, nullptr, 'o'},
			{"nonetwork", no_argument, nullptr, 'N'},
			{"network", no_argument, nullptr, 'n'},
			{"record", no_argument, nullptr, 'r'},

			{"lobby", optional_argument, nullptr, 'l'},

			{"debug-opengl", no_argument, &C4Config::Active().Graphics.DebugOpenGL, 1},
			{"config", required_argument, nullptr, 0},
			{"show-licenses", no_argument, nullptr, 0},
			{nullptr, 0, nullptr, 0}
		};
		int option_index = 0;
		c = getopt_long (argc, argv, "abc:d:f:",
			long_options, &option_index);
     		// no more options
		if (c == -1)
			break;
		switch (c)
		{
		case 0:
			// Signup
			if (SEqualNoCase(long_options[option_index].name, "signup"))
			{
				C4Game::Active().NetworkActive = true;
			}
			// League
			if (SEqualNoCase(long_options[option_index].name, "league"))
			{
				C4Game::Active().NetworkActive = true;
				C4Config::Active().Network.MasterServerSignUp = true;
			}
			// Legal stuff
			if (SEqualNoCase(long_options[option_index].name, "show-licenses"))
			{
				std::string sep{"\n=================================\n"};
				for (const auto& license : OCLicenses)
					Log((sep + license.path + ": " + license.name + sep + license.content + "\n").c_str());
				Quit();
			}
			if (SEqualNoCase(long_options[option_index].name, "seed"))
			{
				HasFixedSeed = true;
				FixedSeed = strtol(optarg, nullptr, 10);
			}
			if (SEqualNoCase(long_options[option_index].name, "capture-frames"))
				CaptureFramesDir = optarg;
			if (SEqualNoCase(long_options[option_index].name, "capture-interval"))
				CaptureInterval = std::max<int32_t>(1, strtol(optarg, nullptr, 10));
			if (SEqualNoCase(long_options[option_index].name, "capture-mode"))
			{
				if (SEqualNoCase(optarg, "screen"))
					CaptureMode = FrameCaptureMode::Screen;
				else if (SEqualNoCase(optarg, "world"))
					CaptureMode = FrameCaptureMode::World;
				else
					LogF("ERROR: --capture-mode expects 'world' or 'screen', got '%s'", optarg);
			}
			if (SEqualNoCase(long_options[option_index].name, "capture-at-frames"))
			{
				std::stringstream ss(optarg);
				std::string item;
				while (std::getline(ss, item, ','))
				{
					if (!item.empty())
						CaptureAtFrames.insert(static_cast<int32_t>(strtol(item.c_str(), nullptr, 10)));
				}
			}
			if (SEqualNoCase(long_options[option_index].name, "debug-actions"))
				ParseDebugActions(optarg);
			if (SEqualNoCase(long_options[option_index].name, "control-socket"))
				C4DebugControl::Get().SetEndpoint(optarg);
			if (SEqualNoCase(long_options[option_index].name, "quit-after-frames"))
				QuitAfterFrames = std::max<int32_t>(0, strtol(optarg, nullptr, 10));
			if (SEqualNoCase(long_options[option_index].name, "save-at-frame"))
			{
				// N:path, the path may contain colons itself (Windows drive letters)
				char *path = nullptr;
				SaveAtFrame = std::max<int32_t>(0, strtol(optarg, &path, 10));
				if (*path == ':') SaveAtFramePath = path + 1;
				if (!SaveAtFrame || SaveAtFramePath.empty())
				{
					Log("--save-at-frame expects N:path");
					SaveAtFrame = 0;
				}
			}
			// Config: Already handled earlier.
			break;
		// Lobby
		case 'l':
			C4Game::Active().fLobby = true;
			// lobby timeout specified? (e.g. --lobby=120)
			if (optarg)
			{
				C4Game::Active().iLobbyTimeout = atoi(optarg);
				if (C4Game::Active().iLobbyTimeout < 0) C4Game::Active().iLobbyTimeout = 0;
			}
			break;
		case 'o': C4Game::Active().fObserve = true; break;
		// Direct join
		case 'j':
			C4Game::Active().NetworkActive = true;
			C4Game::Active().DirectJoinAddress = optarg;
			break;
		case 'K':
			if (optarg && optarg[0])
			{
				LogF("Reading from DebugRec file '%s'", optarg);
				C4Config::Active().General.DebugRecExternalFile = optarg;
			}
			else
				Log("Reading DebugRec from CtrlRec file in scenario record");
			C4Config::Active().General.DebugRec = 1;
			C4Config::Active().General.DebugRecWrite = 0;
			break;
		case 'w':
			if (optarg && optarg[0])
			{
				LogF("Writing to DebugRec file '%s'", optarg);
				C4Config::Active().General.DebugRecExternalFile = optarg;
			}
			else
				Log("Writing DebugRec to CtrlRec file in scenario record");
			C4Config::Active().General.DebugRec = 1;
			C4Config::Active().General.DebugRecWrite = 1;
			break;
		case 'r': C4Game::Active().Record = true; break;
		case 'n': C4Game::Active().NetworkActive = true; break;
		case 'N': C4Game::Active().NetworkActive = false; break;
		// Language override by parameter
		case 'L': C4Config::Active().General.LanguageEx = optarg; break;
		// port overrides
		case 't': C4Config::Active().Network.PortTCP = atoi(optarg); break;
		case 'u': C4Config::Active().Network.PortUDP = atoi(optarg); break;
		// network game password
		case 'p': Network.SetPassword(optarg); break;
		// network game comment
		case 'm': C4Config::Active().Network.Comment.CopyValidated(optarg); break;
		// record dump
		case 'R': C4Game::Active().RecordDumpFile = optarg; break;
		// record stream
		case 'e': C4Game::Active().RecordStream = optarg; break;
		// startup start screen
		case 's': C4Startup::SetStartScreen(optarg); break;
		// additional read-only data path
		case 'd': Reloc.AddPath(optarg); break;
		// debug options
		case 'D': C4Game::Active().DebugPort = atoi(optarg); break;
		case 'P': C4Game::Active().DebugPassword = optarg; break;
		case 'H': C4Game::Active().DebugHost = optarg; break;
		// set custom scenario parameter by command line
		case 'S':
			{
			std::string sopt = optarg;
			int32_t val=1;
			if (std::optional<std::string> soptval = SplitAtChar(sopt, '=')) val=atoi(soptval->c_str());
			C4Game::Active().StartupScenarioParameters.SetValue(sopt.c_str(), val, false);
			}
			break;
		// debug configs
		case 'h':
			C4Game::Active().NetworkActive = true;
			C4Game::Active().fLobby = true;
			C4Config::Active().Network.PortTCP = 11112;
			C4Config::Active().Network.PortUDP = 11113;
			C4Config::Active().Network.MasterServerSignUp = C4Config::Active().Network.LeagueServerSignUp = false;
			break;
		case 'c':
			C4Game::Active().NetworkActive = true;
			C4Game::Active().DirectJoinAddress = "localhost";
			C4Game::Active().fLobby = true;
			C4Config::Active().Network.PortTCP = 11112 + 2*(atoi(optarg)+1);
			C4Config::Active().Network.PortUDP = 11113 + 2*(atoi(optarg)+1);
			break;
		case '?': /* getopt_long already printed an error message. */ break;
		default: assert(!"unexpected getopt_long return value");
		}
	}
	if (!C4Config::Active().Network.MasterServerSignUp)
		C4Config::Active().Network.LeagueServerSignUp = false;
	if (C4Game::Active().fObserve || C4Game::Active().fLobby)
		C4Game::Active().NetworkActive = true;

	while (optind < argc)
	{
		char * szParameter = argv[optind++];
		{ // Strip trailing / that result from tab-completing unpacked c4groups
			int iLen = std::strlen(szParameter);
			if (iLen > 5 && szParameter[iLen-1] == '/' && szParameter[iLen-5] == '.' && szParameter[iLen-4] == 'o' && szParameter[iLen-3] == 'c')
			{
				szParameter[iLen-1] = '\0';
			}
		}
		// Scenario file
		if (SEqualNoCase(GetExtension(szParameter),"ocs"))
		{
			if(IsGlobalPath(szParameter))
				C4Game::Active().SetScenarioFilename(szParameter);
			else
				C4Game::Active().SetScenarioFilename((std::string(GetWorkingDirectory()) + DirSep + szParameter).c_str());

			continue;
		}
		if (SEqualNoCase(GetFilename(szParameter),"scenario.txt"))
		{
			C4Game::Active().SetScenarioFilename(szParameter);
			continue;
		}
		// Player file
		if (SEqualNoCase(GetExtension(szParameter),"ocp"))
		{
			if(IsGlobalPath(szParameter))
				AddModule(C4Game::Active().PlayerFilenames, szParameter);
			else
				AddModule(C4Game::Active().PlayerFilenames, std::string(GetWorkingDirectory()) + DirSep + szParameter);

			continue;
		}
		// Definition file
		if (SEqualNoCase(GetExtension(szParameter),"ocd"))
		{
			AddModule(C4Game::Active().DefinitionFilenames,szParameter);
			continue;
		}
		// Key file
		if (SEqualNoCase(GetExtension(szParameter),"c4k"))
		{
			C4Application::Instance().IncomingKeyfile = szParameter;
			continue;
		}
		// Update file
		if (SEqualNoCase(GetExtension(szParameter),"ocu"))
		{
			C4Application::Instance().IncomingUpdate = szParameter;
			continue;
		}
		// record stream
		if (SEqualNoCase(GetExtension(szParameter),"c4r"))
		{
			C4Game::Active().RecordStream = szParameter;
		}
		// Direct join by URL
		if (SEqual2NoCase(szParameter, "clonk:") || SEqual2NoCase(szParameter, "openclonk:"))
		{
			// Store address
			std::string &address = C4Game::Active().DirectJoinAddress;
			address = std::strchr(szParameter, ':') + 1;
			// Remove slashes at both ends
			address.erase(0, address.find_first_not_of('/'));
			address.erase(address.find_last_not_of('/') + 1);
			// Special case: if the target address is "update" then this is used for update initiation by url
			if (EqualsNoCase(address, "update"))
			{
				C4Application::Instance().CheckForUpdates = true;
				address.clear();
				continue;
			}
			// Special case: start the mod dialog and initiate installation of a mod.
			const std::string_view install_mod_command = "installmod";
			if (StartsWithNoCase(address, install_mod_command))
			{
				// The parameter after the command, without the slash
				if (address.size() > install_mod_command.size() + 1)
				{
					C4Startup::SetStartScreen("mods", address.c_str() + install_mod_command.size() + 1);
				}
				address.clear();
				continue;
			}
			// Self-enable network
			C4Game::Active().NetworkActive = true;
			continue;
		}
	}

#ifdef _WIN32
	// Clean up some forward/backward slach confusion since many internal OC file functions cannot handle both
	ReplaceChar(C4Game::Active().ScenarioFilename, AltDirectorySeparator, DirectorySeparator);
	ReplaceChar(C4Game::Active().PlayerFilenames, AltDirectorySeparator, DirectorySeparator);
	ReplaceChar(C4Game::Active().DefinitionFilenames, AltDirectorySeparator, DirectorySeparator);
	std::replace(begin(IncomingKeyfile), end(IncomingKeyfile), AltDirectorySeparator, DirectorySeparator);
	std::replace(begin(IncomingUpdate), end(IncomingUpdate), AltDirectorySeparator, DirectorySeparator);
	ReplaceChar(C4Game::Active().RecordStream, AltDirectorySeparator, DirectorySeparator);
#endif

	// Default to editor if scenario given, player mode otherwise
	if (isEditor == 2)
		isEditor = !C4Game::Active().ScenarioFilename.empty() && !C4Config::Active().General.OpenScenarioInGameMode;

	// record?
	C4Game::Active().Record = C4Game::Active().Record || (C4Config::Active().Network.LeagueServerSignUp && C4Game::Active().NetworkActive);

	// startup dialog required?
	QuitAfterGame = !isEditor && C4Game::Active().HasScenario();
}

void C4Application::ApplyResolutionConstraints()
{
	// Not changing the resolution always works anyway
	if (C4Config::Active().Graphics.ResX == -1 && C4Config::Active().Graphics.ResY == -1)
		return;
	// Enumerate display modes
	int32_t idx = -1, iXRes, iYRes, iBitDepth, iRefreshRate;
	int32_t best_match = -1;
	uint32_t best_delta = ~0;
	while (GetIndexedDisplayMode(++idx, &iXRes, &iYRes, &iBitDepth, &iRefreshRate, C4Config::Active().Graphics.Monitor))
	{
		if (iBitDepth != C4Draw::COLOR_DEPTH) continue;
		uint32_t delta = std::abs(C4Config::Active().Graphics.ResX*C4Config::Active().Graphics.ResY - iXRes*iYRes);
		if (!delta && iBitDepth == C4Draw::COLOR_DEPTH && iRefreshRate == C4Config::Active().Graphics.RefreshRate)
			return; // Exactly the expected mode
		if (delta < best_delta)
		{
			// Better match than before
			best_match = idx;
			best_delta = delta;
		}
	}
	if (best_match != -1)
	{
		// Apply next-best mode
		GetIndexedDisplayMode(best_match, &iXRes, &iYRes, &iBitDepth, &iRefreshRate, C4Config::Active().Graphics.Monitor);
		if (iXRes != C4Config::Active().Graphics.ResX || iYRes != C4Config::Active().Graphics.ResY)
			// Don't warn if only bit depth changes
			// Also, lang table not loaded yet
			LogF("Warning: The selected resolution %dx%d is not available and has been changed to %dx%d.", C4Config::Active().Graphics.ResX, C4Config::Active().Graphics.ResY, iXRes, iYRes);
		C4Config::Active().Graphics.ResX = iXRes; C4Config::Active().Graphics.ResY = iYRes;
		C4Config::Active().Graphics.RefreshRate = iRefreshRate;
	}
}

bool C4Application::PreInit()
{
	// startup dialog: Only use if no next mission has been provided
	bool fUseStartupDialog = !C4Game::Active().HasScenario();

	// Load graphics early, before we draw anything, since we need shaders
	// loaded to draw.
	C4Game::Active().SetInitProgress(0.0f);
	Log(LoadResStr("IDS_PRC_GFXRES"));
	if (!GraphicsResource.Init()) return false;
	C4Game::Active().SetInitProgress(fUseStartupDialog ? 10.0f : 1.0f);

	// Startup message board
	if (!isEditor)
		if (C4Config::Active().Graphics.ShowStartupMessages || C4Game::Active().NetworkActive)
		{
			C4Facet cgo; cgo.Set(FullScreen.pSurface.get(),0,0,C4GUI::GetScreenWdt(), C4GUI::GetScreenHgt());
			GraphicsSystem.MessageBoard->Init(cgo,true);
		}

	// init loader: Black screen for first start if a video is to be shown; otherwise default spec
	if (fUseStartupDialog && !isEditor)
	{
		if (!GraphicsSystem.InitLoaderScreen(C4CFN_StartupBackgroundMain))
			{ LogFatal(LoadResStr("IDS_PRC_ERRLOADER")); return false; }
	}
	C4Game::Active().SetInitProgress(fUseStartupDialog ? 20.0f : 2.0f);

	if (!C4Game::Active().PreInit()) return false;

	// Music
	if (!MusicSystem.Init("frontend"))
		Log(LoadResStr("IDS_PRC_NOMUSIC"));

	C4Game::Active().SetInitProgress(fUseStartupDialog ? 34.0f : 2.0f);

	// Sound
	if (!SoundSystem.Init())
		Log(LoadResStr("IDS_PRC_NOSND"));

	// Play some music! - after sound init because sound system might be needed by music system
	if (fUseStartupDialog && !isEditor && C4Config::Active().Sound.FEMusic)
		MusicSystem.Play();

	C4Game::Active().SetInitProgress(fUseStartupDialog ? 35.0f : 3.0f);

	if (fUseStartupDialog)
	{
		AppState = C4AS_Startup;
		// default record?
		C4Game::Active().Record = C4Game::Active().Record || C4Config::Active().General.DefRec;
		// if no scenario or direct join has been specified, get game startup parameters by startup dialog
		if (!isEditor)
			C4Startup::InitStartup();
	}
	// directly launch scenario / network game
	else
	{
		AppState = C4AS_StartGame;
	}

	return true;
}

bool C4Application::ProcessCallback(const char *szMessage, int iProcess)
{
	C4Application::Instance().Console.Out(szMessage);
	return true;
}

void C4Application::Clear()
{
	C4DebugControl::Get().Shutdown();
	// Startup dialogs and fonts are freed here rather than in Quit()
	C4Startup::Unload();
	GraphicsResource.ClearFonts();
	C4Game::Active().Clear();
	NextMission.clear();
	// stop timer
	if (pGameTimer)
	{
		Remove(pGameTimer.get());
		pGameTimer.reset();
	}
	// quit irc
	IRCClient.Close();
	// close system group (System.ocg)
	SystemGroup.Close();
	// Log
	if (Languages.HasStringTable()) // Avoid (double and undefined) message on (second?) shutdown...
		Log(LoadResStr("IDS_PRC_DEINIT"));
	// Clear external language packs and string table
	Languages.Clear();
	Languages.ClearLanguage();
	// gamepad clear
	pGamePadControl.reset();
	// music system clear
	MusicSystem.Clear();
	SoundSystem.Clear();
	RestoreVideoMode();
	// clear editcursor holding graphics before clearing draw
	Console.EditCursor.Clear();
	// Clear background pre-warmer caches before tearing down OpenGL / exit
	C4PackCache::Shutdown();
	C4MaterialTextureCache::Shutdown();
	// Clear direct draw (late, because it's needed for e.g. Log)
	ClearDraw();
	// Close window
	FullScreen.Clear();
	Console.Clear();
	// There might be pending saves - do them after the fullscreen windows got closed
	// so the app just remains as a lingering process until saving is done
	CPNGFile::WaitForSaves();
	// The very final stuff
	C4AbstractApp::Clear();
}

void C4Application::Quit()
{
	C4DebugControl::Get().Shutdown();
	FlushUnfulfilledDebugCaptures();
	// Participants should not be cleared for usual startup dialog

	// Save config if there was no loading error
	if (C4Config::Active().ConfigLoaded) C4Config::Active().Save();
#ifdef OC_PLATFORM_WEB
	EM_ASM({ if (Module.onOpenClonkFilesChanged) Module.onOpenClonkFilesChanged(); });
#endif
	// Only stop the main loop here. Quit is often called from a dialog callback
	// or within a modal dialog's message loop, so the startup dialogs and fonts
	// must stay alive until those return; Clear() frees them.
	C4AbstractApp::Quit();
	AppState = C4AS_Quit;
}

void C4Application::OpenGame(const char * scenario)
{
	if (AppState == C4AS_Game && C4Game::Active().IsPreLobbyInit())
		return;
	if (AppState == C4AS_Startup)
	{
		if (scenario) C4Game::Active().SetScenarioFilename(scenario);
		AppState = C4AS_StartGame;
	}
	else
	{
		SetNextMission(scenario);
		AppState = C4AS_AfterGame;
	}

}

void C4Application::QuitGame()
{
	// reinit desired? Do restart
	if (!QuitAfterGame || !NextMission.empty())
	{
		AppState = C4AS_AfterGame;
	}
	else
	{
		Quit();
	}
}

bool C4Application::GameTick()
{
	bool sim_advanced = false;
	C4DebugControl::Get().Poll(GetAppStateName(), RenderFrameCounter);
	// Exec depending on game state
	switch (AppState)
	{
	case C4AS_None:
		assert(AppState != C4AS_None);
		break;
	case C4AS_Quit:
		// Do nothing, the main loop will exit soon
		break;
	case C4AS_PreInit:
		if (!PreInit()) Quit();
		break;
	case C4AS_Startup:
		GraphicsSystem.Tick();
		SoundSystem.Execute();
		MusicSystem.Execute();
		if (pGamePadControl) pGamePadControl->Execute();
		// wait for the user to start a game
		break;
	case C4AS_StartGame:
	{
		// Keep startup menu open during pre-lobby network setup / client connect so
		// transitioning to the lobby (and aborting back) avoids flashing a loading screen.
		const bool defer_close_startup =
			!isEditor && !QuitAfterGame && C4Startup::IsOpen() &&
			(C4Game::Active().pJoinReference || !C4Game::Active().DirectJoinAddress.empty() ||
			 (C4Game::Active().NetworkActive && C4Game::Active().fLobby));
		// immediate progress to next state; OpenGame will enter HandleMessage-loops in startup and lobby!
		if (!defer_close_startup)
			C4Startup::CloseStartup();
		AppState = C4AS_Game;
#ifdef WITH_QT_EDITOR
		// Notify console
		if (isEditor) Console.OnStartGame();
#endif
		// first-time game initialization
		if (!C4Game::Active().Init())
		{
			// set error flag (unless this was a lobby user abort)
			if (!C4Game::Active().LobbyUserAbort)
				C4Game::Active().fQuitWithError = true;
			// If we aborted/failed before InitGame() while launched from C4Startup,
			// return directly to the menu without tearing down & reloading the engine.
			if (C4Game::Active().IsPreLobbyInit() && AppState != C4AS_Quit && !fQuitMsgReceived &&
			    !QuitAfterGame && !isEditor && C4Startup::GetIfLoaded())
			{
				if (!C4Startup::IsOpen() && NextMission.empty() && !C4Game::Active().ScenarioFilename.empty())
					C4Startup::SetLastPlayedScenario(C4Game::Active().ScenarioFilename);
				C4Game::Active().ClearPreLobbyInit();
				AppState = C4AS_Startup;
				C4Startup::ResumeStartup();
				break;
			}
			// no start: Regular QuitGame; this may reset the engine to startup mode if desired
			QuitGame();
			break;
		}
		if (g_start_paused)
			C4Game::Active().Pause();
		if(C4Config::Active().Graphics.Windowed == 2 && FullScreenMode())
		{
			C4Application::Instance().SetVideoMode(GetConfigWidth(), GetConfigHeight(), C4Config::Active().Graphics.RefreshRate, C4Config::Active().Graphics.Monitor, true);
			SyncVideoMode();
		}
		if (!isEditor)
			pWindow->GrabMouse(true);
		// Gamepad events have to be polled here so that the controller
		// connection state is always up-to-date before players are
		// joining.
		if (pGamePadControl) pGamePadControl->Execute();
		break;
	}
	case C4AS_AfterGame:
		// remember played scenario so scenario selection can re-select it on return
		if (NextMission.empty() && !C4Game::Active().ScenarioFilename.empty())
			C4Startup::SetLastPlayedScenario(C4Game::Active().ScenarioFilename);
		// stop game
		C4Game::Active().Clear();
		if(C4Config::Active().Graphics.Windowed == 2 && NextMission.empty() && !isEditor)
		{
			C4Application::Instance().SetVideoMode(GetConfigWidth(), GetConfigHeight(), C4Config::Active().Graphics.RefreshRate, C4Config::Active().Graphics.Monitor, false);
			// apply the final window size before PreInit draws the startup screen
			SyncVideoMode();
		}
		if (!isEditor)
			pWindow->GrabMouse(false);
		AppState = C4AS_PreInit;
		// if a next mission is desired, set to start it
		if (!NextMission.empty())
		{
			C4Game::Active().SetScenarioFilename(NextMission.c_str());
			C4Game::Active().fLobby = C4Game::Active().NetworkActive;
			C4Game::Active().fObserve = false;
			NextMission.clear();
		}
		break;
	case C4AS_Game:
		// Game
		if (C4Game::Active().IsRunning)
			sim_advanced = C4Game::Active().Execute();
		C4DebugControl::Get().OnAfterGameTick();
		if (C4Game::Active().IsRunning)
			ProcessGameFrameDebugActions();
		if (SaveAtFrame && C4Game::Active().IsRunning && C4Game::Active().FrameCounter >= SaveAtFrame)
		{
			SaveAtFrame = 0;
			SaveGameAtSyncPoint();
		}
		if (g_quit_on_gameover && C4Game::Active().GameOver)
		{
			C4ControlSyncCheck sync_check;
			sync_check.Set();
			LogF("Quitting on game over at frame %d, sync value %08x (%s)", static_cast<int>(C4Game::Active().FrameCounter), static_cast<unsigned>(sync_check.GetHash()), sync_check.GetDescription().c_str());
			Quit();
			break;
		}
		if (QuitAfterFrames && C4Game::Active().IsRunning && C4Game::Active().FrameCounter >= QuitAfterFrames)
		{
			// Log the values the network compares to detect desyncs, so that
			// tests can compare runs. Reading them does not change the game.
			C4ControlSyncCheck sync_check;
			sync_check.Set();
			LogF("Quitting after %d frames, sync value %08x (%s)", static_cast<int>(C4Game::Active().FrameCounter), static_cast<unsigned>(sync_check.GetHash()), sync_check.GetDescription().c_str());
			Quit();
			break;
		}
		// Fullscreen main menu and UI animations tick at fixed simulation rate
		if (!isEditor && FullScreen.MainMenu)
			FullScreen.MainMenu->Execute();
		GraphicsSystem.Tick();
		// Sound
		SoundSystem.Execute();
		MusicSystem.Execute();
		// Gamepad
		if (pGamePadControl) pGamePadControl->Execute();
		break;
	}
	return sim_advanced;
}

void C4Application::SaveGameAtSyncPoint()
{
	// Savegames do not contain the state of the synchronized random number
	// generator. Synchronizing first resets it to the game's random seed, the
	// same state a game resumed from the savegame starts with.
	// That is only possible in a local game, network clients synchronize
	// through control packets.
	if (Network.isEnabled())
	{
		Log("ERROR: --save-at-frame is not supported in network games");
		return;
	}
	// Save at the same point as a network host saves the runtime join
	// savegame: before the OnSynchronized callbacks, which run again when the
	// savegame is loaded.
	C4Game::Active().SyncClearance();
	C4Game::Active().Synchronize(false, [this]
	{
		C4GameSaveSavegame save;
		if (save.Save(SaveAtFramePath.c_str()))
			LogF("Saved game at frame %d to %s", static_cast<int>(C4Game::Active().FrameCounter), SaveAtFramePath.c_str());
		else
			LogF("ERROR: Saving game at frame %d to %s failed", static_cast<int>(C4Game::Active().FrameCounter), SaveAtFramePath.c_str());
	});
}

void C4Application::Draw()
{
	// Graphics

	// Fullscreen mode
	if (!isEditor)
		FullScreen.Execute();
	// Console mode
	else
		Console.Execute();

	C4DebugControl::Get().Poll(GetAppStateName(), RenderFrameCounter);
	C4DebugControl::Get().OnAfterDraw();

	// Run after drawing, while the render context is current (required on WebGL too).
	if (!g_pending_world_captures.empty() && !isEditor && AppState == C4AS_Game && C4Game::Active().IsRunning)
	{
		auto pending = std::move(g_pending_world_captures);
		g_pending_world_captures.clear();
		for (const auto &path : pending)
		{
			CPNGFile::WaitForSaves();
			bool captured = GraphicsSystem.DoSaveScreenshot(true, path.c_str(), 1.0f);
			CPNGFile::WaitForSaves();
			LogF("OCDEBUG_CAPTURE: mode=world ok=%d render=%d game=%d state=%s path=%s",
			     (captured && FileExists(path.c_str())) ? 1 : 0,
			     static_cast<int>(RenderFrameCounter), static_cast<int>(C4Game::Active().FrameCounter),
			     GetAppStateName(), path.c_str());
		}
	}

	// Execute non-capture render-frame actions safely after PageFlip has completed.
	if (!g_deferred_render_actions.empty())
	{
		auto queued = std::move(g_deferred_render_actions);
		g_deferred_render_actions.clear();
		for (const auto &act : queued)
			ExecuteDebugAction(act, nullptr);
	}
}

const char *C4Application::GetAppStateName() const
{
	switch (AppState)
	{
	case C4AS_None: return "None";
	case C4AS_PreInit: return "PreInit";
	case C4AS_Startup: return "Startup";
	case C4AS_StartGame: return "StartGame";
	case C4AS_Game: return "Game";
	case C4AS_AfterGame: return "AfterGame";
	case C4AS_Quit: return "Quit";
	}
	return "Unknown";
}

void C4Application::ParseDebugActions(const char *spec)
{
	if (!spec || !*spec) return;
	std::string content;
	const bool from_file = (spec[0] == '@');
	if (from_file)
	{
		std::ifstream in(spec + 1);
		if (!in)
		{
			LogF("ERROR: --debug-actions could not open file: %s", spec + 1);
			return;
		}
		std::ostringstream buf;
		buf << in.rdbuf();
		content = buf.str();
	}
	else
	{
		content = spec;
	}

	auto trim = [](std::string s) {
		size_t a = s.find_first_not_of(" \t\r\n");
		if (a == std::string::npos) return std::string();
		size_t b = s.find_last_not_of(" \t\r\n");
		return s.substr(a, b - a + 1);
	};

	std::string token;
	auto flush = [&]() {
		std::string line = trim(token);
		token.clear();
		if (line.empty() || line[0] == '#') return;
		// Format: [r|f]<frame>:<verb>[:<arg>]
		size_t c1 = line.find(':');
		if (c1 == std::string::npos || c1 < 2 || (line[0] != 'r' && line[0] != 'f' && line[0] != 'R' && line[0] != 'F'))
		{
			LogF("ERROR: invalid --debug-actions entry (expected r<N>:verb[:arg] or f<N>:verb[:arg]): %s", line.c_str());
			return;
		}
		std::string num_str = line.substr(1, c1 - 1);
		char *endptr = nullptr;
		long frame_val = strtol(num_str.c_str(), &endptr, 10);
		if (!endptr || *endptr != '\0' || frame_val < 0)
		{
			LogF("ERROR: invalid frame number in --debug-actions entry: %s", line.c_str());
			return;
		}
		DebugAction act;
		act.on_render = (line[0] == 'r' || line[0] == 'R');
#ifdef USE_CONSOLE
		if (act.on_render)
		{
			LogF("ERROR: render-frame (r<N>) --debug-actions are not supported in headless/console builds: %s", line.c_str());
			return;
		}
#endif
		act.frame = static_cast<int32_t>(frame_val);
		size_t c2 = line.find(':', c1 + 1);
		if (c2 == std::string::npos)
		{
			act.verb = trim(line.substr(c1 + 1));
		}
		else
		{
			act.verb = trim(line.substr(c1 + 1, c2 - c1 - 1));
			act.arg = trim(line.substr(c2 + 1));
		}
		DebugActions.push_back(std::move(act));
	};

	for (size_t i = 0; i < content.size(); ++i)
	{
		char ch = content[i];
		if (ch == '\n')
		{
			flush();
		}
		else if (!from_file && ch == '\\' && i + 1 < content.size() && content[i + 1] == ';')
		{
			token.push_back(';');
			++i;
		}
		else if (!from_file && ch == ';')
		{
			flush();
		}
		else
		{
			token.push_back(ch);
		}
	}
	flush();
}

void C4Application::ExecuteDebugAction(const DebugAction &action, C4Surface *surface)
{
	const char *timeline = action.on_render ? "r" : "f";
	const int32_t cur = action.on_render ? RenderFrameCounter : C4Game::Active().FrameCounter;
	if (SEqualNoCase(action.verb.c_str(), "screen"))
	{
		if (action.arg.empty())
		{
			Log("ERROR: debug-action 'screen' requires a destination path");
			return;
		}
#ifdef USE_CONSOLE
		LogF("ERROR: OCDEBUG_CAPTURE: mode=screen ok=0 reason=headless path=%s", action.arg.c_str());
		return;
#endif
		if (surface)
		{
			CPNGFile::WaitForSaves();
			bool ok = surface->SavePNG(action.arg.c_str(), false, false, true);
			CPNGFile::WaitForSaves();
			LogF("OCDEBUG_CAPTURE: mode=screen ok=%d render=%d game=%d state=%s size=%dx%d path=%s",
			     (ok && FileExists(action.arg.c_str())) ? 1 : 0,
			     static_cast<int>(RenderFrameCounter), static_cast<int>(C4Game::Active().FrameCounter),
			     GetAppStateName(), surface->Wdt, surface->Hgt, action.arg.c_str());
		}
		else
		{
			g_pending_screen_captures.push_back(action.arg);
		}
	}
	else if (SEqualNoCase(action.verb.c_str(), "world"))
	{
		if (action.arg.empty())
		{
			Log("ERROR: debug-action 'world' requires a destination path");
			return;
		}
#ifdef USE_CONSOLE
		LogF("ERROR: OCDEBUG_CAPTURE: mode=world ok=0 reason=headless path=%s", action.arg.c_str());
		return;
#endif
		// Defer until Draw() so the GL render context is guaranteed current (including WebGL).
		g_pending_world_captures.push_back(action.arg);
	}
	else if (SEqualNoCase(action.verb.c_str(), "key"))
	{
		C4KeyCode code = C4KeyCodeEx::String2KeyCode(action.arg);
		if (code == KEY_Default || code == KEY_Undefined)
		{
			LogF("ERROR: debug-action 'key' unknown key name: %s", action.arg.c_str());
			return;
		}
		LogF("OCDEBUG_ACTION: %s%d key=%s", timeline, static_cast<int>(cur), action.arg.c_str());
		C4Game::Active().DoKeyboardInput(code, KEYEV_Down, false, false, false, false, nullptr);
		C4Game::Active().DoKeyboardInput(code, KEYEV_Up, false, false, false, false, nullptr);
	}
	else if (SEqualNoCase(action.verb.c_str(), "click"))
	{
		int32_t x = 0, y = 0;
		if (sscanf(action.arg.c_str(), "%d,%d", &x, &y) != 2)
		{
			LogF("ERROR: debug-action 'click' expects x,y (got '%s')", action.arg.c_str());
			return;
		}
		LogF("OCDEBUG_ACTION: %s%d click=%d,%d", timeline, static_cast<int>(cur), static_cast<int>(x), static_cast<int>(y));
		C4GUI::MouseMove(C4MC_Button_None, x, y, 0, nullptr);
		C4GUI::MouseMove(C4MC_Button_LeftDown, x, y, 0, nullptr);
		C4GUI::MouseMove(C4MC_Button_LeftUp, x, y, 0, nullptr);
	}
	else if (SEqualNoCase(action.verb.c_str(), "resize"))
	{
		int32_t w = 0, h = 0;
		if (sscanf(action.arg.c_str(), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0)
		{
			LogF("ERROR: debug-action 'resize' expects WxH (got '%s')", action.arg.c_str());
			return;
		}
		LogF("OCDEBUG_ACTION: %s%d resize=%dx%d", timeline, static_cast<int>(cur), static_cast<int>(w), static_cast<int>(h));
		SetVideoMode(w, h, C4Config::Active().Graphics.RefreshRate, C4Config::Active().Graphics.Monitor, false);
		SyncVideoMode();
	}
	else if (SEqualNoCase(action.verb.c_str(), "script"))
	{
		if (!C4Game::Active().IsRunning)
		{
			Log("ERROR: debug-action 'script' requires a running game");
			return;
		}
		LogF("OCDEBUG_ACTION: %s%d script=%s", timeline, static_cast<int>(cur), action.arg.c_str());
		if (action.arg.find(';') != std::string::npos)
		{
			std::string wrapped = std::string("func _() { ") + action.arg + "; }";
			ScriptEngine.AulExec.DirectExec(ScriptEngine.GetPropList(), wrapped.c_str(), "debug-action", false, nullptr, true);
		}
		else
		{
			ScriptEngine.AulExec.DirectExec(ScriptEngine.GetPropList(), action.arg.c_str(), "debug-action", false, nullptr, false);
		}
	}
	else if (SEqualNoCase(action.verb.c_str(), "quit"))
	{
		LogF("OCDEBUG_ACTION: %s%d quit", timeline, static_cast<int>(cur));
		Quit();
	}
	else
	{
		LogF("ERROR: unknown debug-action verb '%s'", action.verb.c_str());
	}
}

void C4Application::ProcessGameFrameDebugActions()
{
	if (DebugActions.empty() || !C4Game::Active().IsRunning) return;
	for (auto &act : DebugActions)
	{
		if (!act.on_render && !act.done && C4Game::Active().FrameCounter >= act.frame)
		{
			act.done = true;
			ExecuteDebugAction(act, nullptr);
		}
	}
}

void C4Application::OnBeforePageFlip(C4Surface *surface)
{
	if (InScreenCapture || !surface) return;
	struct Guard { bool &flag; explicit Guard(bool &f) : flag(f) { flag = true; } ~Guard() { flag = false; } } guard(InScreenCapture);

	++RenderFrameCounter;

	C4DebugControl::Get().OnBeforePageFlip(surface, RenderFrameCounter);

	if (!g_pending_screen_captures.empty())
	{
		auto pending = std::move(g_pending_screen_captures);
		g_pending_screen_captures.clear();
		for (const auto &path : pending)
		{
			CPNGFile::WaitForSaves();
			bool ok = surface->SavePNG(path.c_str(), false, false, true);
			CPNGFile::WaitForSaves();
			LogF("OCDEBUG_CAPTURE: mode=screen ok=%d render=%d game=%d state=%s size=%dx%d path=%s",
			     (ok && FileExists(path.c_str())) ? 1 : 0,
			     static_cast<int>(RenderFrameCounter), static_cast<int>(C4Game::Active().FrameCounter),
			     GetAppStateName(), surface->Wdt, surface->Hgt, path.c_str());
		}
	}

	if (!CaptureFramesDir.empty() && CaptureMode == FrameCaptureMode::Screen)
	{
		bool due = CaptureAtFrames.empty()
			? (RenderFrameCounter % CaptureInterval == 0)
			: (CaptureAtFrames.count(RenderFrameCounter) > 0);
		if (due)
		{
			CPNGFile::WaitForSaves();
			std::string filename = strprintf("%s/render%06d.png", CaptureFramesDir.c_str(), static_cast<int>(RenderFrameCounter));
			bool ok = surface->SavePNG(filename.c_str(), false, false, true);
			LogF("OCDEBUG_CAPTURE: mode=screen ok=%d render=%d game=%d state=%s size=%dx%d path=%s",
			     ok ? 1 : 0,
			     static_cast<int>(RenderFrameCounter), static_cast<int>(C4Game::Active().FrameCounter),
			     GetAppStateName(), surface->Wdt, surface->Hgt, filename.c_str());
		}
	}

	for (auto &act : DebugActions)
	{
		if (act.on_render && !act.done && RenderFrameCounter >= act.frame)
		{
			act.done = true;
			// Only screen captures run pre-swap inside PageFlip; defer other verbs until Draw() completes.
			if (SEqualNoCase(act.verb.c_str(), "screen"))
				ExecuteDebugAction(act, surface);
			else
				g_deferred_render_actions.push_back(act);
		}
	}
}

void C4Application::CaptureFrameIfDue()
{
	if (CaptureFramesDir.empty() || CaptureMode != FrameCaptureMode::World || !C4Game::Active().IsRunning) return;
	static int32_t last_frame = -1;
	int32_t frame = C4Game::Active().FrameCounter;
	if (frame == last_frame) return;
	bool due = CaptureAtFrames.empty()
		? (frame % CaptureInterval == 0)
		: (CaptureAtFrames.count(frame) > 0);
	if (!due) return;
	last_frame = frame;
	// Keep at most one image in flight so a long capture cannot pile up memory.
	CPNGFile::WaitForSaves();
	std::string filename = strprintf("%s/frame%06d.png", CaptureFramesDir.c_str(), static_cast<int>(frame));
	if (!GraphicsSystem.DoSaveScreenshot(true, filename.c_str(), 1.0f))
		LogF("Frame capture failed: %s", filename.c_str());
}

void C4Application::SetGameTickDelay(int iDelay)
{
	if (!pGameTimer) return;
	// --unthrottled overrides any speed requested by scripts
	if (Unthrottled) iDelay = 0;
	pGameTimer->SetGameTickDelay(iDelay);
}

uint32_t C4Application::GetGameTickDelay() const
{
	return pGameTimer ? pGameTimer->GetGameTickDelay() : 26;
}

int32_t C4Application::GetSlowDrawTime() const
{
	return pGameTimer ? static_cast<int32_t>(pGameTimer->GetSlowDrawTime().count() / 1000) : 0;
}

float C4Application::CalculateUIScale(int32_t iXRes, int32_t iYRes, int32_t iConfigScale, bool fEditor)
{
	// Editor windows have their own size; their dialogs are not zoomed
	if (fEditor) return 1.0f;
	// Fixed scale set by the user
	if (iConfigScale > 0) return Clamp<int32_t>(iConfigScale, 50, 400) / 100.0f;
	// Automatic: the UI covers as much of the screen as it does on a 1280x720 screen without
	// scaling. Rounding down to quarter steps avoids odd factors that blur the GUI graphics.
	// Small screens keep the unscaled UI, because the menus need at least about 800x600 UI pixels.
	if (iXRes <= 0 || iYRes <= 0) return 1.0f;
	const float fScale = std::min(iXRes / 1280.0f, iYRes / 720.0f);
	return std::max(1.0f, std::floor(fScale * 4.0f + 0.25f) / 4.0f);
}

float C4Application::CalculateHUDScale(int32_t iXRes, int32_t iYRes, int32_t iConfigScale, bool fEditor)
{
	// Editor viewports scale their HUD themselves (see C4Viewport::GetGUIZoom)
	if (fEditor) return 1.0f;
	// The HUD is a third larger than the menus
	if (iConfigScale > 0) return Clamp<int32_t>(iConfigScale, 50, 400) / 75.0f;
	// Automatic: the HUD covers as much of the screen as it does on a 960x540 screen without
	// scaling. It may shrink on small screens, unlike the menus.
	if (iXRes <= 0 || iYRes <= 0) return 1.0f;
	const float fScale = std::min(iXRes / 960.0f, iYRes / 540.0f);
	return std::max(0.5f, std::floor(fScale * 4.0f + 0.25f) / 4.0f);
}

void C4Application::UpdateUIScale(unsigned int iXRes, unsigned int iYRes)
{
	UIScale = CalculateUIScale(iXRes, iYRes, C4Config::Active().Graphics.UIScale, isEditor);
	HUDScale = CalculateHUDScale(iXRes, iYRes, C4Config::Active().Graphics.UIScale, isEditor);
	// The fonts are rendered again for the new scale in C4GraphicsResource::ReloadResolutionDependantFiles
}

void C4Application::OnResolutionChanged(unsigned int iXRes, unsigned int iYRes)
{
	UpdateUIScale(iXRes, iYRes);
	// Update the primary surface size first: pDraw->OnResolutionChanged recreates the clipper,
	// which derives the GL viewport from the render target height. With a stale height the
	// viewport ends up vertically offset until something else resets the clipper (visible as
	// the startup loader background jumping when the main menu appears).
	if (pWindow && pWindow->pSurface)
		pWindow->pSurface->UpdateSize(iXRes, iYRes);
	// notify game
	if (pDraw)
	{
		C4Game::Active().OnResolutionChanged(iXRes, iYRes);
		pDraw->OnResolutionChanged(iXRes, iYRes);
	}
	if (pWindow)
	{
		if (!FullScreenMode())
		{
			// the window size is stored in points, like SetSize expects it
			C4Rect r;
			pWindow->GetSize(&r);
			const float density = pWindow->GetPixelDensity();
			C4Config::Active().Graphics.WindowX = static_cast<int32_t>(std::lround(r.Wdt / density));
			C4Config::Active().Graphics.WindowY = static_cast<int32_t>(std::lround(r.Hgt / density));
		}
	}
}

void C4Application::OnKeyboardLayoutChanged()
{
	// re-resolve all keys
	C4Game::Active().OnKeyboardLayoutChanged();
	if (AppState == C4AS_Startup || C4Startup::IsOpen()) C4Startup::Get()->OnKeyboardLayoutChanged();
}

bool C4Application::SetGameFont(const char *szFontFace, int32_t iFontSize)
{
#ifndef USE_CONSOLE
	// safety
	if (!szFontFace || !*szFontFace || iFontSize<1 || std::strlen(szFontFace)>CFG_MaxString) return false;
	// first, check if the selected font can be created at all
	// check regular font only - there's no reason why the other fonts couldn't be created
	CStdFont TestFont;
	if (!GraphicsResource.FontLoader.InitFont(&TestFont, szFontFace, C4FontLoader::C4FT_Main, iFontSize, &GraphicsResource.Files, true, GetFontScale()))
		return false;
	// OK; reinit all fonts
	std::string sOldFont = C4Config::Active().General.RXFontName;
	int32_t iOldFontSize = C4Config::Active().General.RXFontSize;
	C4Config::Active().General.RXFontName = szFontFace;
	C4Config::Active().General.RXFontSize = iFontSize;
	if (!GraphicsResource.InitFonts() || !C4Startup::Get()->Graphics.InitFonts())
	{
		// failed :o
		// shouldn't happen. Better restore config.
		C4Config::Active().General.RXFontName = sOldFont.c_str();
		C4Config::Active().General.RXFontSize = iOldFontSize;
		return false;
	}
#endif
	// save changes
	return true;
}

void C4Application::OnCommand(const char *szCmd)
{
	if (AppState == C4AS_Game)
		C4Game::Active().MessageInput.ProcessInput(szCmd);
	else if (AppState == C4AS_Startup)
	{
		AppState = C4AS_PreInit;
		C4Game::Active().SetScenarioFilename(szCmd);
	}
}

void C4Application::Activate()
{
}

void C4Application::SetNextMission(const char *szMissionFilename)
{
	// set next mission if any is desired
	if (szMissionFilename)
	{
		NextMission = szMissionFilename;
		// scenarios tend to use the wrong slash
		std::replace(begin(NextMission), end(NextMission), AltDirectorySeparator, DirectorySeparator);
	}
	else
		NextMission.clear();
}

void C4Application::NextTick()
{
	if (!pGameTimer) return;
	pGameTimer->Set();
}

bool C4Application::FullScreenMode()
{
	if(isEditor)
		return false;
	if(!C4Config::Active().Graphics.Windowed)
		return true;
	if(C4Config::Active().Graphics.Windowed == 2 && C4Game::Active().IsRunning)
		return true;
	return false;
}

// *** C4ApplicationGameTimer

C4ApplicationGameTimer::C4ApplicationGameTimer()
{
#ifdef _WIN32
	if (C4Config::Active().General.MMTimer)
	{
		TIMECAPS tc;
		if (timeGetDevCaps(&tc, sizeof(tc)) == TIMERR_NOERROR)
		{
			winTimerResolution = Clamp<UINT>(1, tc.wPeriodMin, tc.wPeriodMax);
			timeBeginPeriod(winTimerResolution);
		}
	}
	// High-resolution manual-reset waitable timer avoids Windows 10/11 background
	// timer coalescing (critical for headless servers and background multiplayer)
	// and gives sub-millisecond frame pacing for 60/120/144+ FPS.
	using CreateWaitableTimerExWFn = HANDLE(WINAPI *)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
	constexpr DWORD kManualReset = 0x00000001;
	constexpr DWORD kHighResolution = 0x00000002;
	if (HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll"))
	{
		if (auto fn = reinterpret_cast<CreateWaitableTimerExWFn>(GetProcAddress(kernel32, "CreateWaitableTimerExW")))
		{
			hWaitableTimer = fn(nullptr, nullptr, kManualReset | kHighResolution, TIMER_ALL_ACCESS);
		}
	}
	if (!hWaitableTimer)
	{
		hWaitableTimer = CreateWaitableTimerW(nullptr, TRUE, nullptr);
	}
	if (hWaitableTimer)
	{
		ArmWaitableTimer(Duration::zero());
	}
#endif
}

C4ApplicationGameTimer::~C4ApplicationGameTimer()
{
#ifdef _WIN32
	if (hWaitableTimer)
	{
		CloseHandle(hWaitableTimer);
		hWaitableTimer = nullptr;
	}
	if (winTimerResolution)
	{
		timeEndPeriod(winTimerResolution);
		winTimerResolution = 0;
	}
#endif
}

#ifdef _WIN32
void C4ApplicationGameTimer::ArmWaitableTimer(Duration waitUs)
{
	if (!hWaitableTimer) return;
	std::lock_guard<std::mutex> lock(timerMutex);
	LARGE_INTEGER dueTime;
	if (bForceNextTick.load(std::memory_order_acquire) || waitUs <= Duration::zero())
	{
		dueTime.QuadPart = 0;
	}
	else
	{
		// Relative time in 100-nanosecond intervals (negative = relative)
		dueTime.QuadPart = -static_cast<LONGLONG>(waitUs.count()) * 10;
	}
	SetWaitableTimer(hWaitableTimer, &dueTime, 0, nullptr, nullptr, FALSE);
}
#endif

void C4ApplicationGameTimer::SetGameTickDelay(uint32_t iDelay)
{
	iGameTickDelay = iDelay;
#ifdef _WIN32
	if (hWaitableTimer)
	{
		ArmWaitableTimer(ComputeWaitDuration());
	}
#endif
	Changed();
}

void C4ApplicationGameTimer::Set()
{
	bForceNextTick.store(true, std::memory_order_release);
#ifdef _WIN32
	if (hWaitableTimer)
	{
		ArmWaitableTimer(Duration::zero());
		return;
	}
#endif
	Notify();
}

C4ApplicationGameTimer::Duration C4ApplicationGameTimer::GetTargetRenderInterval() const
{
#ifdef USE_CONSOLE
	// Headless mode: no rendering cadence needed
	return Duration::max();
#else
	if (!C4Application::Instance().Active)
	{
		// Match C4GraphicsSystem::MAX_BACKGROUND_FPS (5 FPS) when unfocused
		return Duration(200000);
	}
	if (C4Config::Active().Graphics.MaxFPS > 0)
	{
		return Duration(1000000 / C4Config::Active().Graphics.MaxFPS);
	}
	if (!C4Application::Instance().isEditor)
	{
		if (C4Config::Active().Graphics.VSync)
		{
			// When VSync is active and actually blocking on swap, let SwapWindow pace rendering.
			if (C4Application::Instance().pDraw && C4Application::Instance().pDraw->IsVSyncActive() && !vsyncFallbackActive)
			{
				return Duration::zero();
			}
		}
		else
		{
			// VSync off and MaxFPS == 0: uncapped
			return Duration::zero();
		}
	}
	// Editor (Qt disables VSync) or non-blocking VSync fallback: cap to display refresh rate
	int32_t refresh_hz = C4Application::Instance().GetDisplayRefreshRate(C4Config::Active().Graphics.Monitor);
	if (refresh_hz <= 0) refresh_hz = C4Config::Active().Graphics.RefreshRate;
	if (refresh_hz <= 0) refresh_hz = 60;
	return Duration(1000000 / refresh_hz);
#endif
}

C4ApplicationGameTimer::Duration C4ApplicationGameTimer::ComputeWaitDuration() const
{
	const bool paused_unthrottled = (iGameTickDelay == 0) && C4Application::Instance().IsInGameState() && C4Game::Active().IsRunning && C4Game::Active().IsPaused();
	if (!initialized || (iGameTickDelay == 0 && !paused_unthrottled) || bForceNextTick.load(std::memory_order_acquire) || C4Application::Instance().IsInImmediateState())
	{
		return Duration::zero();
	}

	const TimePoint now = Clock::now();
	const Duration simInterval = std::chrono::milliseconds(paused_unthrottled ? 26 : iGameTickDelay);
	const Duration elapsed = std::chrono::duration_cast<Duration>(now - lastTime);
	Duration simRemaining = simInterval - (simAccumulator + elapsed);
	if (simRemaining < Duration::zero()) simRemaining = Duration::zero();

	Duration waitUs = simRemaining;

#ifndef USE_CONSOLE
	const Duration renderInterval = GetTargetRenderInterval();
	if (renderInterval == Duration::zero())
	{
		waitUs = Duration::zero();
	}
	else if (renderInterval != Duration::max())
	{
		Duration renderRemaining = std::chrono::duration_cast<Duration>(nextRenderTime - now);
		if (renderRemaining < Duration::zero()) renderRemaining = Duration::zero();
		if (renderRemaining < waitUs) waitUs = renderRemaining;
	}
#endif
	return waitUs;
}

C4TimeMilliseconds C4ApplicationGameTimer::GetNextTick(C4TimeMilliseconds tNow)
{
	const Duration waitUs = ComputeWaitDuration();
	if (waitUs <= Duration::zero())
	{
		return tNow;
	}
#ifdef _WIN32
	// On Windows with a high-resolution waitable timer, let the kernel timer wake
	// WaitForMultipleObjects cleanly instead of triggering early via integer ms truncation.
	if (hWaitableTimer)
	{
		return tNow + static_cast<uint32_t>((waitUs.count() + 999) / 1000);
	}
#endif
	// Within 0.5 ms of deadline: wake immediately so we don't oversleep by a whole OS tick
	if (waitUs.count() <= 500)
	{
		return tNow;
	}
	return tNow + static_cast<uint32_t>(waitUs.count() / 1000);
}

C4ApplicationGameTimer::Duration C4ApplicationGameTimer::DrawFrame()
{
	const TimePoint tPreDraw = Clock::now();
	C4Application::Instance().Draw();
	lastDrawEnd = Clock::now();
	const Duration drawTime = std::chrono::duration_cast<Duration>(lastDrawEnd - tPreDraw);
	if (C4Application::Instance().GraphicsSystem.DidDrawLastFrame())
		drawCatchUp.OnDraw(drawTime);
	return drawTime;
}

bool C4ApplicationGameTimer::Execute(int iTimeout, pollfd *)
{
	// Drain any pending NextTick() wakeup signal
	CheckAndReset();
	const bool forceTick = bForceNextTick.exchange(false, std::memory_order_acq_rel);

	const TimePoint now = Clock::now();
	if (!initialized)
	{
		initialized = true;
		lastTime = now;
		nextRenderTime = now;
	}

	Duration dt = std::chrono::duration_cast<Duration>(now - lastTime);
	lastTime = now;
	// Clamp large stalls (loading screens, debugger breaks, alt-tab) to avoid spiral of death
	dt = drawCatchUp.LimitElapsed(dt);

	// Immediate state transitions (PreInit / StartGame / AfterGame) should not wait on tick pacing
	if (C4Application::Instance().IsInImmediateState())
	{
		C4Application::Instance().GameTick();
		simAccumulator = Duration::zero();
		lastSimAdvanced = false;
		C4Application::Instance().GraphicsSystem.SetRenderAlpha(1.0f);
		nextRenderTime = Clock::now();
		lastTime = nextRenderTime;
#ifdef _WIN32
		ArmWaitableTimer(ComputeWaitDuration());
#endif
		return true;
	}

	// Unthrottled (--unthrottled) or explicit catch-up / fast-forward (FullSpeed / network catch-up)
	const bool paused_unthrottled = (iGameTickDelay == 0) && C4Application::Instance().IsInGameState() && C4Game::Active().IsRunning && C4Game::Active().IsPaused();
	if ((iGameTickDelay == 0 && !paused_unthrottled) || forceTick)
	{
		lastSimAdvanced = C4Application::Instance().GameTick();
		C4Application::Instance().CaptureFrameIfDue();
		if (iGameTickDelay > 0 && lastSimAdvanced && drawCatchUp.IsDrawingSlow())
		{
			// The time spent on drawing until now still counts. Fast-forward plays at least FrameSkip times as
			// fast as normal.
			const bool chained = bForceNextTick.load(std::memory_order_acquire);
			const Duration simInterval = std::chrono::milliseconds(iGameTickDelay);
			const int speed = C4Game::Active().FullSpeed ? C4Game::Active().FrameSkip : 1;
			simAccumulator = std::max(simAccumulator + speed * dt - simInterval, Duration::zero());
			// Network catch-up is not limited by the time that has passed
			const bool ticksDue = simAccumulator >= simInterval || (chained && !C4Game::Active().FullSpeed);
			if (ticksDue && now - lastDrawEnd < drawCatchUp.GetCatchUpTime())
				C4Game::Active().DoSkipFrame = true;
			else if (chained && !C4Game::Active().DoSkipFrame)
				simAccumulator = Duration::zero();
		}
		else
		{
			simAccumulator = Duration::zero();
		}
		C4Application::Instance().GraphicsSystem.SetRenderAlpha(1.0f);

		if (!C4Game::Active().DoSkipFrame)
		{
			DrawFrame();
		}
		else
		{
			C4Game::Active().DoSkipFrame = false;
		}
		nextRenderTime = Clock::now();
#ifdef _WIN32
		ArmWaitableTimer(ComputeWaitDuration());
#endif
		return true;
	}

	// Fixed-timestep simulation accumulator (~38 Hz by default)
	const Duration simInterval = std::chrono::milliseconds(paused_unthrottled ? 26 : iGameTickDelay);
	simAccumulator += dt;

	int ticksRun = 0;
	bool simAdvanced = false;
	while (simAccumulator >= simInterval && drawCatchUp.MayTick(ticksRun, std::chrono::duration_cast<Duration>(Clock::now() - now)))
	{
		simAccumulator -= simInterval;
		++ticksRun;
		const bool tickAdvanced = C4Application::Instance().GameTick();
		if (tickAdvanced)
		{
			simAdvanced = true;
		}
		C4Application::Instance().CaptureFrameIfDue();

		if (C4Application::Instance().IsQuittingGame() || !C4Application::Instance().IsInGameState() || iGameTickDelay == 0)
		{
			break;
		}
		// A forced tick runs right away, but not if that would lose the time spent on drawing
		if (bForceNextTick.load(std::memory_order_acquire) && !drawCatchUp.IsDrawingSlow())
		{
			break;
		}
		// Paused or waiting for the network: there is nothing to catch up with
		if (!tickAdvanced && ticksRun >= C4DrawCatchUp::MaxTicks)
		{
			break;
		}
	}

	[[maybe_unused]] bool overloaded = false;
	if (simAccumulator >= simInterval)
	{
		// Simulation fell behind real time; drop excess accumulated time to prevent spiral of death
		simAccumulator = Duration::zero();
		overloaded = true;
	}

	if (ticksRun > 0)
	{
		lastSimAdvanced = simAdvanced;
	}

	if (C4Application::Instance().IsInGameState() && C4Game::Active().IsRunning && C4Game::Active().IsPaused())
	{
		simAccumulator = Duration::zero();
	}

#ifndef USE_CONSOLE
	// When paused or waiting for network, hold exact simulation state with no forward interpolation
	const bool canInterpolate = C4Application::Instance().IsInGameState() && C4Game::Active().IsRunning && !C4Game::Active().IsPaused()
		&& lastSimAdvanced && iGameTickDelay > 0 && !bForceNextTick.load(std::memory_order_acquire);
	const float alpha = canInterpolate
		? Clamp(static_cast<float>(simAccumulator.count()) / static_cast<float>(simInterval.count()), 0.0f, 1.0f)
		: 1.0f;

	const Duration renderInterval = GetTargetRenderInterval();
	const bool renderDue = (renderInterval == Duration::zero()) || (now + Duration(500) >= nextRenderTime);

	if (renderDue)
	{
		// Do not skip all frames if the game is too slow all the time
		const bool skipForOverload = overloaded && C4Game::Active().Parameters.AutoFrameSkip && Clock::now() - lastDrawEnd < C4DrawCatchUp::MaxCatchUp;
		if (C4Game::Active().DoSkipFrame || skipForOverload)
		{
			C4Game::Active().DoSkipFrame = false;
		}
		else
		{
			C4Application::Instance().GraphicsSystem.SetRenderAlpha(alpha);
			const Duration drawTime = DrawFrame();

			// Detect non-blocking VSync (e.g. software renderer or driver override) so we don't busy-spin
			if (C4Application::Instance().GraphicsSystem.DidDrawLastFrame() && C4Config::Active().Graphics.VSync && C4Config::Active().Graphics.MaxFPS == 0
				&& !C4Application::Instance().isEditor && C4Application::Instance().pDraw && C4Application::Instance().pDraw->IsVSyncActive())
			{
				if (drawTime < std::chrono::milliseconds(1))
				{
					if (++fastSwapCount >= 10)
					{
						vsyncFallbackActive = true;
					}
				}
				else
				{
					fastSwapCount = 0;
					vsyncFallbackActive = false;
				}
			}
		}

		const TimePoint postNow = Clock::now();
		if (renderInterval > Duration::zero())
		{
			nextRenderTime += renderInterval;
			// Prevent burst of catch-up draws if a frame took longer than renderInterval
			if (nextRenderTime < postNow - renderInterval)
			{
				nextRenderTime = postNow;
			}
		}
		else
		{
			nextRenderTime = postNow;
		}
	}
#endif

#ifdef _WIN32
	ArmWaitableTimer(ComputeWaitDuration());
#endif
	return true;
}

bool C4ApplicationGameTimer::IsLowPriority() { return true; }
