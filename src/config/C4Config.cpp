/*
 * OpenClonk, http://www.openclonk.org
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

/* Game configuration as stored in registry */

#include "C4Include.h"
#include "C4ForbidLibraryCompilation.h"
#include "config/C4Config.h"

#include "C4Version.h"
#include "c4group/C4Components.h"
#include "network/C4Network2.h"

#include "platform/C4Window.h"
#include "platform/StdRegistry.h"

#ifdef HAVE_SYS_STAT_H
#include <sys/stat.h>
#endif
#ifdef HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif

#ifdef USE_CONSOLE
#define DONCOFF 0
#else
#define DONCOFF 1
#endif

#include "game/C4Application.h"

void C4ConfigGeneral::CompileFunc(StdCompiler *compiler)
{
	// For those without the ability to intuitively guess what the falses and trues mean:
	// its mkNamingAdapt(field, name, default, fPrefillDefault, fStoreDefault)
	// where fStoreDefault writes out the value to the config even if it's the same as the default.
	compiler->Value(mkNamingAdapt(Name,             "Name",               ""             ));
	compiler->Value(mkNamingAdapt(Language,         "Language",           "", false, true));
	compiler->Value(mkNamingAdapt(LanguageEx,       "LanguageEx",         "", false, true));
	compiler->Value(mkNamingAdapt(Participants,     "Participants",       ""             ));

	// deliberately not grandfathering UserPath setting, since it was written to config by default
	compiler->Value(mkNamingAdapt(ConfigUserPath,   "UserDataPath",       "", false, true));
	compiler->Value(mkNamingAdapt(ModsDataPath,     "ModsDataPath",       "", false, true));
	// assimilate old data
	compiler->Value(mkNamingAdapt(Adopt.PlayerPath, "PlayerPath",       ""));

	// temporary path only set during updates
	compiler->Value(mkNamingAdapt(TempUpdatePath,   "TempUpdatePath",     ""));

	compiler->Value(mkNamingAdapt(MissionAccess,    "MissionAccess",      "", false, true));
	compiler->Value(mkNamingAdapt(FPS,                 "FPS",                0              ));
	compiler->Value(mkNamingAdapt(DefRec,              "DefRec",             0              ));
	compiler->Value(mkNamingAdapt(ScreenshotFolder,    "ScreenshotFolder",   "Screenshots",  false, true));
	compiler->Value(mkNamingAdapt(ModsFolder,          "ModsFolder",         "mods",  false, true));
	compiler->Value(mkNamingAdapt(ScrollSmooth,        "ScrollSmooth",       4              ));
	compiler->Value(mkNamingAdapt(AlwaysDebug,         "DebugMode",          0              ));
	compiler->Value(mkNamingAdapt(OpenScenarioInGameMode, "OpenScenarioInGameMode", 0   )); 
#ifdef _WIN32
	compiler->Value(mkNamingAdapt(MMTimer,             "MMTimer",            1              ));
#endif
	compiler->Value(mkNamingAdapt(RXFontName,       "FontName",           C4DEFAULT_FONT_NAME,   false, true));
	compiler->Value(mkNamingAdapt(RXFontSize,          "FontSize",           14,            false, true));
	compiler->Value(mkNamingAdapt(GamepadEnabled,      "GamepadEnabled",     true           ));
	compiler->Value(mkNamingAdapt(FirstStart,          "FirstStart",         true           ));
	compiler->Value(mkNamingAdapt(ConfigResetSafety,   "ConfigResetSafety",  static_cast<int32_t>(ConfigResetSafetyVal) ));
}

void C4ConfigDeveloper::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(AutoFileReload,      "AutoFileReload",     1                    , false, true));
	compiler->Value(mkNamingAdapt(TodoFilename,     "TodoFilename",       "{SCENARIO}/TODO.txt", false, true));
	compiler->Value(mkNamingAdapt(AltTodoFilename,  "AltTodoFilename2",   "{USERPATH}/TODO.txt", false, true));
	compiler->Value(mkNamingAdapt(MaxScriptMRU,        "MaxScriptMRU",       30                   , false, false));
	compiler->Value(mkNamingAdapt(DebugShapeTextures,  "DebugShapeTextures", 0                    , false, true));
	compiler->Value(mkNamingAdapt(ShowHelp,            "ShowHelp",           true                 , false, false));
	for (int32_t i = 0; i < CFG_MaxEditorMRU; ++i)
	{
		compiler->Value(mkNamingAdapt(RecentlyEditedSzenarios[i], FormatString("EditorMRU%02d", (int)i).c_str(), "", false, false));
	}
}

void C4ConfigDeveloper::AddRecentlyEditedScenario(const char *filename)
{
	if (!filename || !*filename)
	{
		return;
	}
	// Put given scenario first in list by moving all other scenarios down
	// Check how many scenarios to move down the list. Stop moving down when the given scenario is in the list
	int32_t move_down_num;
	for (move_down_num = 0; move_down_num < CFG_MaxEditorMRU - 1; ++move_down_num)
	{
		if (RecentlyEditedSzenarios[move_down_num] == filename)
		{
			break;
		}
	}
	// Move them down
	for (int32_t i = move_down_num; i > 0; --i)
	{
		RecentlyEditedSzenarios[i] = RecentlyEditedSzenarios[i - 1];
	}
	// Put current scenario in
	RecentlyEditedSzenarios[0] = filename;
}

void C4ConfigGraphics::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(ResX,                  "ResolutionX",         -1             ,false, true));
	compiler->Value(mkNamingAdapt(ResY,                  "ResolutionY",         -1             ,false, true));
	compiler->Value(mkNamingAdapt(WindowX,               "WindowX",              800           ,false, true));
	compiler->Value(mkNamingAdapt(WindowY,               "WindowY",              600           ,false, true));
	compiler->Value(mkNamingAdapt(RefreshRate,           "RefreshRate",          0             ));
	compiler->Value(mkNamingAdapt(SplitscreenDividers,   "SplitscreenDividers",  1             ));
	compiler->Value(mkNamingAdapt(ShowStartupMessages,   "ShowStartupMessages",  1             ,false, true));
	compiler->Value(mkNamingAdapt(VerboseObjectLoading,  "VerboseObjectLoading", 0             ));
	compiler->Value(mkNamingAdapt(MenuTransparency,      "MenuTransparency",     1             ,false, true));
	compiler->Value(mkNamingAdapt(UpperBoard,            "UpperBoard",           1             ,false, true));
	compiler->Value(mkNamingAdapt(ShowClock,             "ShowClock",            0             ,false, true));
	compiler->Value(mkNamingAdapt(ShowCrewNames,         "ShowCrewNames",        1             ,false, true));
	compiler->Value(mkNamingAdapt(ShowCrewCNames,        "ShowCrewCNames",       0             ,false, true));
	compiler->Value(mkNamingAdapt(Windowed,              "Windowed",             0             ,false, true));
	compiler->Value(mkNamingAdapt(PXSGfx,                "PXSGfx"  ,             1             ));
	compiler->Value(mkNamingAdapt(Gamma,                 "Gamma"  ,              100           ));
	compiler->Value(mkNamingAdapt(Monitor,               "Monitor",              0             )); // 0 = D3DADAPTER_DEFAULT
	compiler->Value(mkNamingAdapt(MaxRefreshDelay,       "MaxRefreshDelay",      30            ));
	compiler->Value(mkNamingAdapt(NoOffscreenBlits,      "NoOffscreenBlits",     1             ));
	compiler->Value(mkNamingAdapt(MultiSampling,         "MultiSampling",        4             ));
	compiler->Value(mkNamingAdapt(AutoFrameSkip,         "AutoFrameSkip",        1          ));
	compiler->Value(mkNamingAdapt(VSync,                 "VSync",                1          ));
	compiler->Value(mkNamingAdapt(MaxFPS,                "MaxFPS",               0          ));
	compiler->Value(mkNamingAdapt(MouseCursorSize,       "MouseCursorSize",      50            ));
	compiler->Value(mkNamingAdapt(UIScale,               "UIScale",              0             ));
}

void C4ConfigSound::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(RXSound,               "Sound",                DONCOFF       ,false, true));
	compiler->Value(mkNamingAdapt(RXMusic,               "Music",                DONCOFF       ,false, true));
	compiler->Value(mkNamingAdapt(FEMusic,               "MenuMusic",            DONCOFF       ,false, true));
	compiler->Value(mkNamingAdapt(FESamples,             "MenuSound",            DONCOFF       ,false, true));
	compiler->Value(mkNamingAdapt(Verbose,               "Verbose",              0             ));
	compiler->Value(mkNamingAdapt(MusicVolume,           "MusicVolume2",         40            ,false, true));
	compiler->Value(mkNamingAdapt(SoundVolume,           "SoundVolume",          100           ,false, true));
}

void C4ConfigNetwork::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(ControlRate,             "ControlRate",          1            ,false, true));
	compiler->Value(mkNamingAdapt(ControlPreSend,          "ControlPreSend",       -1            ));
	compiler->Value(mkNamingAdapt(WorkPath,             "WorkPath",             "Network"     ,false, true));
	compiler->Value(mkNamingAdapt(Lobby,                   "Lobby",                0             ));
	compiler->Value(mkNamingAdapt(NoRuntimeJoin,           "NoRuntimeJoin",        1             ,false, true));
	compiler->Value(mkNamingAdapt(NoReferenceRequest,      "NoReferenceRequest",   0             ));
	compiler->Value(mkNamingAdapt(MaxResSearchRecursion,   "MaxResSearchRecursion",1             ,false, true));
	compiler->Value(mkNamingAdapt(Comment,                 "Comment",              ""            ,false, true));
	compiler->Value(mkNamingAdapt(PortTCP,                 "PortTCP",              C4NetStdPortTCP       ,false, true));
	compiler->Value(mkNamingAdapt(PortUDP,                 "PortUDP",              C4NetStdPortUDP       ,false, true));
	compiler->Value(mkNamingAdapt(EnableUPnP,              "EnableUPnP",           1             , false, true));
	// Tell other clients only about 127.0.0.1, so that processes on one machine
	// talk over loopback even if the machine has other interfaces.
	compiler->Value(mkNamingAdapt(LoopbackOnly,            "LoopbackOnly",         0             ));
	compiler->Value(mkNamingAdapt(PortDiscovery,           "PortDiscovery",        C4NetStdPortDiscovery ,false, true));
	compiler->Value(mkNamingAdapt(PortRefServer,           "PortRefServer",        C4NetStdPortRefServer ,false, true));
	compiler->Value(mkNamingAdapt(ControlMode,             "ControlMode",          0             ));
	compiler->Value(mkNamingAdapt(Nick,                    "Nick",                 ""            ,false, true));
	compiler->Value(mkNamingAdapt(MaxLoadFileSize,         "MaxLoadFileSize",      5*1024*1024   ,false, true));

	compiler->Value(mkNamingAdapt(MasterServerSignUp,      "MasterServerSignUp",   1             ));
	compiler->Value(mkNamingAdapt(MasterServerActive,      "MasterServerActive",   0             ));
	compiler->Value(mkNamingAdapt(MasterKeepPeriod,        "MasterKeepPeriod",     60            ));
	compiler->Value(mkNamingAdapt(MasterReferencePeriod,   "MasterReferencePeriod",120           ));
	compiler->Value(mkNamingAdapt(LeagueServerSignUp,      "LeagueServerSignUp",   0             ));
	compiler->Value(mkNamingAdapt(UseAlternateServer,      "UseAlternateServer",   0             ));
	compiler->Value(mkNamingAdapt(AlternateServerAddress,"AlternateServerAddress", "https://league.openclonk.org/league.php"));
	compiler->Value(mkNamingAdapt(UseAlternateModDatabaseServer, "UseAlternateModDatabaseServer", 0));
	compiler->Value(mkNamingAdapt(AlternateModDatabaseServerAddress, "AlternateModDatabaseServerAddress", "https://mods.openclonk.org/api/"));
	compiler->Value(mkNamingAdapt(LastPassword,         "LastPassword",         "Wipf"        ));
#ifdef WITH_AUTOMATIC_UPDATE
	compiler->Value(mkNamingAdapt(UpdateServerAddress,  "UpdateServerAddress",     "https://www.openclonk.org/update/"));
	compiler->Value(mkNamingAdapt(AutomaticUpdate,         "AutomaticUpdate",      0             ,false, true));
	compiler->Value(mkNamingAdapt(LastUpdateTime,          "LastUpdateTime",       0             ));
#endif
	compiler->Value(mkNamingAdapt(AsyncMaxWait,            "AsyncMaxWait",         2             ));
	compiler->Value(mkNamingAdapt(PacketLogging,           "PacketLogging",        0             ));
	

	compiler->Value(mkNamingAdapt(PuncherAddress,       "PuncherAddress",       "netpuncher.openclonk.org:11115"));
	compiler->Value(mkNamingAdapt(mkParAdapt(LastLeagueServer, StdCompiler::RCT_All),     "LastLeagueServer",     ""            ));
	compiler->Value(mkNamingAdapt(mkParAdapt(LastLeaguePlayerName, StdCompiler::RCT_All), "LastLeaguePlayerName", ""            ));
	compiler->Value(mkNamingAdapt(mkParAdapt(LastLeagueAccount, StdCompiler::RCT_All),    "LastLeagueAccount",    ""            ));
	compiler->Value(mkNamingAdapt(mkParAdapt(LastLeagueLoginToken, StdCompiler::RCT_All), "LastLeagueLoginToken", ""            ));
}

void C4ConfigLobby::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(AllowPlayerSave,         "AllowPlayerSave",      0             ,false, false));
	compiler->Value(mkNamingAdapt(CountdownTime,           "CountdownTime",        5             ,false, false));
}

void C4ConfigIRC::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(Server,               "Server",               "irc.euirc.net", false, true));
	compiler->Value(mkNamingAdapt(Nick,                 "Nick",                 ""                    , false, true));
	compiler->Value(mkNamingAdapt(RealName,             "RealName",             ""                    , false, true));
	compiler->Value(mkNamingAdapt(Channel,              "Channel",              "#openclonk"    , false, true));
	compiler->Value(mkNamingAdapt(AllowAllChannels,        "AllowAllChannels",     0                     , false, true));
}

void C4ConfigSecurity::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(WasRegistered,           "WasRegistered",        0                   ));
#ifdef _WIN32
	compiler->Value(mkNamingAdapt(KeyPath,              "KeyPath",              R"(%APPDATA%\)" C4ENGINENAME, false, true));
#elif defined(__linux__)
	compiler->Value(mkNamingAdapt(KeyPath,              "KeyPath",              "$HOME/.clonk/" C4ENGINENICK, false, true));
#elif defined(__APPLE__)
	compiler->Value(mkNamingAdapt(KeyPath,              "KeyPath",              "$HOME/Library/Application Support/" C4ENGINENAME, false, true));
#endif
}

void C4ConfigGamepad::CompileFunc(StdCompiler *compiler, bool buttons_only)
{
	/* The defaults here are for a Logitech Dual Action under Linux-SDL. Better than nothing, I guess. */
	if (!buttons_only)
	{
		for (int i = 0; i < 6; ++i)
		{
			compiler->Value(mkNamingAdapt(AxisMin[i],          FormatString("Axis%dMin", i).c_str(),     0u));
			compiler->Value(mkNamingAdapt(AxisMax[i],          FormatString("Axis%dMax", i).c_str(),     0u));
			compiler->Value(mkNamingAdapt(AxisCalibrated[i],   FormatString("Axis%dCalibrated", i).c_str(), false));
		}
	}
	compiler->Value(mkNamingAdapt(Button[0],               "Button1",              -1          ));
	compiler->Value(mkNamingAdapt(Button[1],               "Button2",              -1          ));
	compiler->Value(mkNamingAdapt(Button[2],               "Button3",              -1          ));
	compiler->Value(mkNamingAdapt(Button[3],               "Button4",              -1          ));
	compiler->Value(mkNamingAdapt(Button[4],               "Button5",              -1          ));
	compiler->Value(mkNamingAdapt(Button[5],               "Button6",              -1          ));
	compiler->Value(mkNamingAdapt(Button[6],               "Button7",              -1          ));
	compiler->Value(mkNamingAdapt(Button[7],               "Button8",              -1          ));
	compiler->Value(mkNamingAdapt(Button[8],               "Button9",              -1          ));
	compiler->Value(mkNamingAdapt(Button[9],               "Button10",             -1          ));
	compiler->Value(mkNamingAdapt(Button[10],              "Button11",             -1          ));
	compiler->Value(mkNamingAdapt(Button[11],              "Button12",             -1          ));
}

void C4ConfigGamepad::ResetButtons()
{
	// loads an empty config for the buttons
	StdCompilerNull Comp; Comp.Compile(mkParAdapt(*this, true));
}

void C4ConfigGamepad::Reset()
{
	// loads an empty config for the gamepad config
	StdCompilerNull Comp; Comp.Compile(mkParAdapt(*this, false));
}

void C4ConfigControls::CompileFunc(StdCompiler *compiler)
{
#ifndef USE_CONSOLE
	if (compiler->isSerializer())
	{
		// The registry compiler is broken with arrays. It doesn't delete extra items if the config got shorter
		// Solve it by defaulting the array before writing to it.
		compiler->Default("UserSets");
	}
	compiler->Value(mkNamingAdapt(UserSets, "UserSets",    C4PlayerControlAssignmentSets()));
	compiler->Value(mkNamingAdapt(MouseAutoScroll,      "MouseAutoScroll",      0 /* change default 33 to enable */ ));
	compiler->Value(mkNamingAdapt(GamepadGuiControl, "GamepadGuiControl",    0,     false, true));
#endif
}


C4Config::C4Config()
{
	Default();
}

C4Config::~C4Config()
{
	ConfigLoaded = false;
}

void C4Config::Default()
{
	// force default values
	StdCompilerNull Comp; Comp.Compile(*this);
	ConfigLoaded = false;
}

std::string C4Config::GetConfigFileName(const char *config_file)
{
	if (config_file)
	{
		// Config filename is specified
		return config_file;
	}
	else
	{
		// Config filename from home
		std::string filename;
		if (const char *home = getenv("HOME"))
		{
			filename = home;
			filename += "/";
		}
#ifdef __APPLE__
		filename += "Library/Preferences/" C4ENGINEID ".config";
#else
		filename += ".clonk/" C4ENGINENICK "/config";
#endif
		return filename;
	}
}

bool C4Config::Load(const char *config_file)
{
	try
	{
#ifdef _WIN32
		// Windows: Default load from registry, if no explicit config file is specified
		if (!config_file)
		{
			StdCompilerConfigRead CfgRead(HKEY_CURRENT_USER, "Software\\" C4CFG_Company "\\" C4ENGINENAME);
			CfgRead.Compile(*this);
		}
		else
#endif
		{
			// Nonwindows or explicit config file: Determine filename to load config from
			std::string filename = GetConfigFileName(config_file);

			// Load config file into buf
			std::optional<std::string> buf = LoadFileToString(filename.c_str());

			if (!buf)
			{
				// Config file not present?
#ifdef __linux__
				if (!config_file)
				{
					std::string filename;
					if (const char *home = getenv("HOME"))
					{
						filename = home;
						filename += "/";
					}
					filename += ".clonk/" C4ENGINENICK;
					CreatePath(filename);
				}
#endif
				// Buggy StdCompiler crashes when compiling a Null-StdStrBuf
				buf = " ";
			}

			// Read config from buffer
			CompileFromBuf<StdCompilerINIRead>(*this, *buf);
		}
	}
	catch (const StdCompiler::Exception &pExc)
	{
		// Configuration file syntax error?
		LogF("Error loading configuration: %s"/*LoadResStr("IDS_ERR_CONFREAD") - restbl not yet loaded*/, pExc.Msg.c_str());
		return false;
	}

	// Config postinit
	General.DeterminePaths();
#ifdef HAVE_WINSOCK
	// Setup WS manually, so c4group doesn't depend on C4NetIO
	WSADATA wsadata;
	bool fWinSock = !WSAStartup(WINSOCK_VERSION, &wsadata);
#endif
	if (Network.Nick == "Unknown")
	{
		char LocalName[25+1];
		*LocalName = 0;
		gethostname(LocalName, 25);
		if (*LocalName)
		{
			Network.Nick = LocalName;
		}
	}
#ifdef HAVE_WINSOCK
	if (fWinSock)
	{
		WSACleanup();
	}
#endif
	General.DefaultLanguage();
	// Warning against invalid ports
	if (Config.Network.PortTCP > 0 && Config.Network.PortTCP == Config.Network.PortRefServer)
	{
		Log("Warning: Network TCP port and reference server port both set to same value - increasing reference server port!");
		++Config.Network.PortRefServer;
		if (Config.Network.PortRefServer >= 65536)
		{
			Config.Network.PortRefServer = C4NetStdPortRefServer;
		}
	}
	if (Config.Network.PortUDP > 0 && Config.Network.PortUDP == Config.Network.PortDiscovery)
	{
		Log("Warning: Network UDP port and LAN game discovery port both set to same value - increasing discovery port!");
		++Config.Network.PortDiscovery;
		if (Config.Network.PortDiscovery >= 65536)
		{
			Config.Network.PortDiscovery = C4NetStdPortDiscovery;
		}
	}
	// Empty nick already defaults to GetRegistrationData("Nick") or
	// Network.LocalName at relevant places.
	ConfigLoaded = true;
	if (config_file)
	{
		ConfigFilename = config_file;
	}
	else
	{
		ConfigFilename.clear();
	}
	return true;
}

bool C4Config::Save()
{
	try
	{
#ifdef _WIN32
		if (ConfigFilename.empty())
		{
			// Windows: Default save to registry, if it wasn't loaded from file
			StdCompilerConfigWrite CfgWrite(HKEY_CURRENT_USER, "Software\\" C4CFG_Company "\\" C4ENGINENAME);
			CfgWrite.Decompile(*this);
		}
		else
#endif
		{
			std::string filename = GetConfigFileName(!ConfigFilename.empty() ? ConfigFilename.c_str() : nullptr);
			StdCompilerINIWrite IniWrite;
			IniWrite.Decompile(*this);
			SaveStringToFile(filename.c_str(), IniWrite.getOutput());
		}
	}
	catch (const StdCompiler::Exception &exception)
	{
		LogF(LoadResStr("IDS_ERR_CONFSAVE"), exception.Msg.c_str());
		return false;
	}
	return true;
}

void C4ConfigGeneral::DeterminePaths()
{
#ifdef _WIN32
	// Exe path
	wchar_t apath[CFG_MaxString];
	if (GetModuleFileNameW(nullptr, apath, CFG_MaxString))
	{
		ExePath = WStrToString(apath);
		TruncatePath(&ExePath);
		AppendBackslash(ExePath);
	}

	// Temp path
	GetTempPathW(CFG_MaxString,apath);
	TempPath = WStrToString(apath);
	if (!TempPath.empty())
	{
		AppendBackslash(TempPath);
	}
#elif defined(PROC_SELF_EXE)
	ExePath.resize(1024);
	ssize_t l = readlink(PROC_SELF_EXE, &ExePath[0], 1024);
	if (l < 0)
	{
		ExePath = ".";
	}
	else
	{
		ExePath.resize(l);
		if (std::optional<std::string> parent = GetParentPath(ExePath.c_str()))
			ExePath = std::move(*parent);
		AppendBackslash(ExePath);
	}
#else
	// Mac: Just use the working directory as ExePath.
	const char *working_directory = GetWorkingDirectory();
	ExePath = working_directory ? working_directory : "";
	AppendBackslash(ExePath);
#endif
#ifndef _WIN32
	// The temp path is shared with every other process, which pick their temp
	// file names the same way (MakeTempFilename() is not atomic). TMPDIR is
	// private to the user on macOS and can be set per process.
	const char *t = getenv("TMPDIR");
	if (t && *t)
	{
		TempPath = t;
		AppendBackslash(TempPath);
	}
	else
	{
		TempPath = "/tmp/";
	}
#else
	// Platforms without a native executable path use the working directory.
	ExePath = GetWorkingDirectory();
	AppendBackslash(ExePath);
#ifdef OC_PLATFORM_WEB
	TempPath = "/oc/tmp/";
#else
	TempPath = "/tmp/";
#endif
#endif

	// Find system-wide data path
#if defined(OC_PLATFORM_WEB)
	SystemDataPath = "/oc/assets";
#elif defined(_WIN32)
	// Use ExePath: on windows, everything is installed to one directory
	SystemDataPath = ExePath;
#elif defined(__APPLE__)
	SystemDataPath = ::Application.GetGameDataPath();
#elif defined(WITH_APPDIR_INSTALLATION)
	// AppDir: layout like normal unix installation, but relative to executable.
	auto str = FormatString("%s%s", ExePath.c_str(), OC_SYSTEM_DATA_DIR);
	SystemDataPath = str;
#elif defined(WITH_AUTOMATIC_UPDATE)
	// WITH_AUTOMATIC_UPDATE builds are our tarball releases and
	// development snapshots, i.e. where the game data is at the
	// same location as the executable.
	SystemDataPath = ExePath;
#elif defined(OC_SYSTEM_DATA_DIR)
	SystemDataPath = OC_SYSTEM_DATA_DIR;
#else
#error Please define OC_SYSTEM_DATA_DIR!
#endif
	AppendBackslash(SystemDataPath);

	// Find user-specific data path
	if (!ConfigUserPath.empty())
	{
		UserDataPath = ConfigUserPath;
	}
	else
	{
#if defined(_WIN32)
		UserDataPath = R"(%APPDATA%\)" C4ENGINENAME;
#elif defined(__APPLE__)
		UserDataPath = "$HOME/Library/Application Support/" C4ENGINENAME;
#else
#ifdef OC_PLATFORM_WEB
		UserDataPath = "/oc/user";
#else
		UserDataPath = "$HOME/.clonk/" C4ENGINENICK;
#endif
#endif
	}
	C4Config::ExpandEnvironmentVariables(&UserDataPath);
	AppendBackslash(UserDataPath);

	// Screenshot path
	ScreenshotPath = UserDataPath;
	ScreenshotPath += ScreenshotFolder;
	AppendBackslash(ScreenshotPath);
	// Mods path
	ModsDataPath = UserDataPath;
	ModsDataPath += ModsFolder;
	AppendBackslash(ModsDataPath);
	// Create user path if it doesn't already exist
	CreatePath(UserDataPath);
}

// The At*Path functions return a pointer into this buffer, which stays valid until the next call.
// Its capacity is kept, so the pointer only moves when a path longer than _MAX_PATH is returned.
static const char *SetAtPathFilename(const std::string &path)
{
	static std::string at_path_filename;
	if (at_path_filename.capacity() < _MAX_PATH_LEN)
	{
		at_path_filename.reserve(_MAX_PATH_LEN);
	}
	at_path_filename.assign(path);
	return at_path_filename.c_str();
}

static std::string JoinPath(const char *path, const char *filename)
{
	std::string result(path ? path : "");
	if (filename)
	{
		result += filename;
	}
	return result;
}

const char* C4Config::AtExePath(const char *filename)
{
	return SetAtPathFilename(JoinPath(General.ExePath.c_str(), filename));
}

const char* C4Config::AtUserDataPath(const char *filename)
{
	return SetAtPathFilename(JoinPath(General.UserDataPath.c_str(), filename));
}

const char* C4Config::AtSystemDataPath(const char *filename)
{
	return SetAtPathFilename(JoinPath(General.SystemDataPath.c_str(), filename));
}

const char* C4Config::AtTempPath(const char *filename)
{
	return SetAtPathFilename(JoinPath(General.TempPath.c_str(), filename));
}

const char* C4Config::AtNetworkPath(const char *filename)
{
	return SetAtPathFilename(JoinPath(JoinPath(General.UserDataPath.c_str(), Network.WorkPath.c_str()).c_str(), filename));
}

const char *C4Config::AtScreenshotPath(const char *filename)
{
	std::string path(General.ScreenshotPath);
	if (!path.empty() && path.back() == DirectorySeparator)
	{
		path.pop_back();
	}
	if (!CreatePath(path))
	{
		path = General.UserDataPath;
	}
	if (path.empty() || path.back() != DirectorySeparator)
	{
		path += DirectorySeparator;
	}
	return SetAtPathFilename(JoinPath(path.c_str(), filename));
}


bool C4ConfigGeneral::CreateSaveFolder(const char *directory, const char *language_title)
{
	// Create directory if needed
	if (!CreatePath(directory))
	{
		return false;
	}
	// Create title component if needed
	std::string language = Config.General.Language.substr(0, 2);
	std::string title_file = FormatString("%s%c%s", directory, DirectorySeparator, C4CFN_WriteTitle);
	std::string title_data = FormatString("%s:%s", language.c_str(), language_title);

	CStdFile file;
	if (!FileExists(title_file.c_str()))
	{
		if (!file.Create(title_file.c_str()) || !file.WriteString(title_data.c_str()) || !file.Close())
		{
			return false;
		}
	}
	// Save folder seems okay
	return true;
}


const char* C4ConfigNetwork::GetLeagueServerAddress()
{
	// Alternate (configurable) league server
	if (UseAlternateServer)
	{
		return AlternateServerAddress.c_str();
	}
	// Standard (hardcoded) official league server
	else
	{
		return "https://league.openclonk.org/league.php";
	}
}

const char* C4ConfigNetwork::GetModDatabaseServerAddress()
{
	// Alternate (configurable) mod database server
	if (UseAlternateModDatabaseServer)
		return AlternateModDatabaseServerAddress.c_str();
	// Standard (hardcoded) official mod database server
	else
		return "https://mods.openclonk.org/api/";
}

void C4ConfigNetwork::CheckPortsForCollisions()
{
	// check for port collisions
	if (PortTCP != -1 && PortTCP == PortRefServer)
	{
		LogSilentF("Network: TCP Port collision, setting defaults");
		PortTCP = C4NetStdPortTCP;
		PortRefServer = C4NetStdPortRefServer;
	}
	if (PortUDP != -1 && PortUDP == PortDiscovery)
	{
		LogSilentF("Network: UDP Port collision, setting defaults");
		PortUDP = C4NetStdPortUDP;
		PortDiscovery = C4NetStdPortDiscovery;
	}
}

void C4ConfigNetwork::SetLeagueLoginData(const char *server_name, const char *player_name, const char *account, const char *login_token)
{
	// ideally, there would be a list to store multiple logins
	// however, we don't really support multiplayer at one computer at the moment anyway
	LastLeagueServer = server_name ? server_name : "";
	LastLeaguePlayerName = player_name ? player_name : "";
	LastLeagueAccount = account ? account : "";
	LastLeagueLoginToken = login_token ? login_token : "";
}

bool C4ConfigNetwork::GetLeagueLoginData(const char *server_name, const char *player_name, std::string *account, std::string *login_token) const
{
	// check if last login matches and store if desired
	if (LastLeagueServer == (server_name ? server_name : "") && LastLeaguePlayerName == (player_name ? player_name : ""))
	{
		*account = LastLeagueAccount;
		*login_token = LastLeagueLoginToken;
		return true;
	}
	return false;
}

void C4ConfigControls::ResetKeys()
{
	UserSets.Clear();
}

const char* C4Config::AtUserDataRelativePath(const char *filename)
{
	// Specified file is located in UserDataPath: return relative path
	return GetRelativePathS(filename, General.UserDataPath.c_str());
}

const char* C4Config::AtSystemDataRelativePath(const char *filename)
{
	// Specified file is located in SystemDataPath: return relative path
	return GetRelativePathS(filename, General.SystemDataPath.c_str());
}

const char* C4Config::AtRelativePath(const char *filename)
{
	const char *path = GetRelativePathS(filename, General.UserDataPath.c_str());
	if (path == filename)
	{
		return GetRelativePathS(filename, General.SystemDataPath.c_str());
	}
	return path;
}

void C4Config::ForceRelativePath(std::string *filename)
{
	assert(filename);
	// Specified file is located in SystemDataPath?
	const char *relative = GetRelativePathS(filename->c_str(), General.SystemDataPath.c_str());
	if (relative != filename->c_str())
	{
		// return relative path
		*filename = std::string(relative);
	}
	else
	{
		// not in ExePath: Is it a global path?
		if (IsGlobalPath(filename->c_str()))
		{
			// then shorten it (e.g. C:\Temp\Missions.ocf\Goldmine.ocs to Missions.ocf\Goldmine.ocs)
			*filename = std::string(GetC4Filename(filename->c_str()));
		}
	}
}

void C4ConfigGeneral::DefaultLanguage()
{
	// No language defined: default to German or English by system language
	if (Language.empty())
	{
		if (IsGermanSystem())
		{
			Language = "DE - Deutsch";
		}
		else
		{
			Language = "US - English";
		}
	}
	// No fallback sequence defined: use primary language list
	if (LanguageEx.empty())
	{
		LanguageEx = GetLanguageSequence(Language.c_str());
	}
}

bool C4Config::Registered()
{
	// Dummy function: to be overloaded in C4Config
	return true;
}

bool C4Config::Init()
{
	return true;
}

const char* C4Config::GetSubkeyPath(const char *subkey)
{
	static std::string key;
#ifdef _WIN32
	key = strprintf(R"(Software\%s\%s\%s)", C4CFG_Company, C4ENGINENAME, subkey);
#else
	key = subkey;
#endif
	return key.c_str();
}

std::string C4ConfigGeneral::GetLanguageSequence(const char *source)
{
	// A condensed list of the language codes in the source list, skipping any
	// whitespace or long language descriptions. Language sequences are comma
	// separated.
	std::string result;
	for (size_t i = 0; std::optional<std::string_view> section = GetSection(source ? source : "", i, ','); i++)
	{
		std::string_view language = *section;
		while (!language.empty() && IsWhiteSpace(language.front())) language.remove_prefix(1);
		language = language.substr(0, 2);
		if (!language.empty())
		{
			if (!result.empty()) result += ',';
			result += language;
		}
	}
	return result;
}

void C4ConfigStartup::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(HideMsgGfxEngineChange,      "HideMsgGfxEngineChange",     0));
	compiler->Value(mkNamingAdapt(HideMsgGfxBitDepthChange,    "HideMsgGfxBitDepthChange",   0));
	compiler->Value(mkNamingAdapt(HideMsgMMTimerChange,        "HideMsgMMTimerChange",       0));
	compiler->Value(mkNamingAdapt(HideMsgStartDedicated,       "HideMsgStartDedicated",      0));
	compiler->Value(mkNamingAdapt(HideMsgPlrTakeOver,          "HideMsgPlrTakeOver",         0));
	compiler->Value(mkNamingAdapt(HideMsgPlrNoTakeOver,        "HideMsgPlrNoTakeOver",       0));
	compiler->Value(mkNamingAdapt(HideMsgNoOfficialLeague,     "HideMsgNoOfficialLeague",    0));
	compiler->Value(mkNamingAdapt(HideMsgIRCDangerous,         "HideMsgIRCDangerous",        0));
	compiler->Value(mkNamingAdapt(AlphabeticalSorting,         "AlphabeticalSorting",        0));
	compiler->Value(mkNamingAdapt(LastPortraitFolderIdx,       "LastPortraitFolderIdx",      0));
}

void C4Config::CompileFunc(StdCompiler *compiler)
{
	compiler->Value(mkNamingAdapt(General,     "General"     ));
	compiler->Value(mkNamingAdapt(Controls,    "Controls"    ));
	for (int i=0; i<C4ConfigMaxGamepads; ++i)
	{
		compiler->Value(mkNamingAdapt(Gamepads[i],     FormatString("Gamepad%d", i).c_str()));
	}
	compiler->Value(mkNamingAdapt(Graphics,    "Graphics"    ));
	compiler->Value(mkNamingAdapt(Sound,       "Sound"       ));
	compiler->Value(mkNamingAdapt(Network,     "Network"     ));
	compiler->Value(mkNamingAdapt(Lobby,       "Lobby"       ));
	compiler->Value(mkNamingAdapt(IRC,         "IRC"         ));
	compiler->Value(mkNamingAdapt(Developer,   "Developer"   ));
	compiler->Value(mkNamingAdapt(Startup,     "Startup"     ));
	compiler->Value(mkNamingAdapt(Security,    "Security"    ));
}

void C4Config::ExpandEnvironmentVariables(std::string *path)
{
#ifdef _WIN32
	wchar_t buf[_MAX_PATH_LEN];
	ExpandEnvironmentStringsW(GetWideChar(path->c_str()), buf, _MAX_PATH);
	*path = WStrToString(buf);
#else // __linux__ or __APPLE___
	// Replace the first $HOME
	const char *home_env = getenv("HOME");
	size_t pos = path->find("$HOME");
	if (home_env && pos != std::string::npos)
		path->replace(pos, std::strlen("$HOME"), home_env);
#endif
}

void C4Config::CleanupTempUpdateFolder()
{
	// Get rid of update path present from before update
	if (!General.TempUpdatePath.empty())
	{
		EraseItem(General.TempUpdatePath.c_str());
		General.TempUpdatePath.clear();
	}
}

const char *C4Config::MakeTempUpdateFolder()
{
	// just pick a temp name
	std::string temp_name(AtTempPath("update"));
	MakeTempFilename(&temp_name);
	General.TempUpdatePath = temp_name;
	CreatePath(General.TempUpdatePath);
	return General.TempUpdatePath.c_str();
}

const char *C4Config::AtTempUpdatePath(const char *filename)
{
	std::string path(General.TempUpdatePath);
	if (path.empty() || path.back() != DirectorySeparator)
	{
		path += DirectorySeparator;
	}
	return SetAtPathFilename(JoinPath(path.c_str(), filename));
}

C4Config Config;
