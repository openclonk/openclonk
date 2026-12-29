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

#ifndef INC_C4Application
#define INC_C4Application

#include "c4group/C4Components.h"
#include "c4group/C4Group.h"
#include "c4group/C4Language.h"
#include "config/C4Config.h"
#include "config/C4Reloc.h"
#include "game/C4DrawCatchUp.h"
#include "network/C4InteractiveThread.h"
#include "platform/C4App.h"
#include "platform/C4MusicSystem.h"
#include "platform/C4SoundSystem.h"

#include <atomic>
#include <chrono>
#include <set>
#include <vector>
#include <mutex>

namespace C4GUI { class Screen; }
class C4ApplicationGameTimer;
class C4AulScriptEngine;
class C4Console;
class C4Draw;
class C4FullScreen;
class C4Game;
class C4GameControl;
class C4GraphicsResource;
class C4GraphicsSystem;
class C4Network2;
class C4StringTable;
class C4TexMgr;
class C4ViewportList;
class CStdGL;

/* Main class to initialize configuration and execute the game */

class C4Application: public C4AbstractApp
{
public:
	C4Application();
	~C4Application() override;

	inline static C4Application *ActiveApplication = nullptr;
	static C4Application &Instance() { assert(ActiveApplication); return *ActiveApplication; }
	static bool HasInstance() { return ActiveApplication != nullptr; }

	class ActiveGuard
	{
		C4Application *prev;
	public:
		explicit ActiveGuard(C4Application &app) : prev(ActiveApplication) { ActiveApplication = &app; }
		~ActiveGuard() { ActiveApplication = prev; }
		ActiveGuard(const ActiveGuard &) = delete;
		ActiveGuard &operator=(const ActiveGuard &) = delete;
	};

private:
	ActiveGuard AppGuard{*this};
public:
	C4Config Config;
private:
	C4Config::ActiveGuard ConfigGuard{Config};
public:
	// Flag for restarting the engine at the end
	bool restartAtEnd{false};
	// main System.ocg in working folder
	C4Group SystemGroup;
	C4Reloc Reloc;
	C4Language Languages;
private:
	std::unique_ptr<C4StringTable> pStrings;
	std::unique_ptr<C4AulScriptEngine> pScriptEngine;
	std::unique_ptr<C4TexMgr> pTexMgr;
	std::unique_ptr<C4GraphicsResource> pGraphicsResource;
	std::unique_ptr<C4ViewportList> pViewports;
	std::unique_ptr<C4GraphicsSystem> pGraphicsSystem;
	std::unique_ptr<C4Console> pConsole;
	std::unique_ptr<C4FullScreen> pFullScreen;
	std::unique_ptr<C4GameControl> pControl;
	std::unique_ptr<C4Network2> pNetwork;
	std::unique_ptr<C4Network2IRCClient> pIRCClient;
	std::unique_ptr<C4GUI::Screen> OwnedGUI;
	std::unique_ptr<C4Draw> OwnedDraw;
public:
	C4StringTable &Strings;
	C4AulScriptEngine &ScriptEngine;
	C4TexMgr &TexMgr;
	C4GraphicsResource &GraphicsResource;
	C4ViewportList &Viewports;
	C4GraphicsSystem &GraphicsSystem;
	C4Console &Console;
	C4FullScreen &FullScreen;
	C4GameControl &Control;
	C4Network2 &Network;
	C4GUI::Screen *pGUI;
	C4Draw *pDraw{nullptr};
	CStdGL *pGL{nullptr};
	void SetDraw(std::unique_ptr<C4Draw> draw, CStdGL *gl = nullptr);
	void ClearDraw();
	C4MusicSystem MusicSystem;
	C4SoundSystem SoundSystem;
	std::unique_ptr<C4GamePadControl> pGamePadControl;
	// Thread for interactive processes (automatically starts as needed)
	C4InteractiveThread InteractiveThread;
	// IRC client for global chat
	C4Network2IRCClient &IRCClient;
	// clear app
	void Clear() override;
	void ClearCommandLine();
	// Tick timing
	bool GameTick();
	void Draw();
	// System.ocg helper funcs
	bool OpenSystemGroup() { return SystemGroup.IsOpen() || SystemGroup.Open(C4CFN_System); }
	void CloseSystemGroup() { SystemGroup.Close(); }
	void SetGameTickDelay(int iDelay);
	uint32_t GetGameTickDelay() const;
	int32_t GetSlowDrawTime() const; // ms to draw a picture if that is slower than the game, otherwise 0
	void OnResolutionChanged(unsigned int iXRes, unsigned int iYRes) override;
	// Screen pixels per UI pixel. Menus, HUD and text are laid out in UI pixels and drawn
	// zoomed by this factor, so they cover the same part of the screen at any resolution.
	float GetUIScale() const { return UIScale; }
	// Screen pixels per UI pixel of the in-game HUD and of texts in the game world. The HUD is
	// larger than the menus, which need more room (see C4Viewport::GetGUIZoom for split screen).
	float GetHUDScale() const { return HUDScale; }
	// Resolution the shared game fonts are rendered at: sharp for both menus and HUD
	float GetFontScale() const { return std::max(UIScale, HUDScale); }
	static float CalculateUIScale(int32_t iXRes, int32_t iYRes, int32_t iConfigScale, bool fEditor);
	static float CalculateHUDScale(int32_t iXRes, int32_t iYRes, int32_t iConfigScale, bool fEditor);
	void OnKeyboardLayoutChanged() override;
	bool SetGameFont(const char *szFontFace, int32_t iFontSize);
	void NextTick();

	void Quit() override;
	void OpenGame(const char * scenario = nullptr); // start game in the next main loop round
	void QuitGame(); // quit game, and application if in fullscreen without startup
	void Activate(); // activate app to gain full focus in OS
	void SetNextMission(const char *szMissionFilename);
	void OnCommand(const char *szCmd) override;

	bool IsQuittingGame() const { return AppState >= C4AS_AfterGame; }
	bool IsInGameState() const { return AppState == C4AS_Game; }
	bool IsInStartupState() const { return AppState == C4AS_PreInit || AppState == C4AS_Startup; } // starting up into the main menu
	bool IsInImmediateState() const { return AppState == C4AS_PreInit || AppState == C4AS_StartGame || AppState == C4AS_AfterGame; }

	const char *GetRevision() const { return Revision.c_str(); }

	// set by ParseCommandLine
	const char *argv0;
	int isEditor{false};
	// set by ParseCommandLine, for manually applying downloaded update packs
	std::string IncomingUpdate;
	// set by ParseCommandLine, for manually invoking an update check by command line or url
	int CheckForUpdates{false};
	// set by ParseCommandLine: run game ticks back to back without frame limiting (for benchmarks/profiling)
	int Unthrottled{false};
	// set by ParseCommandLine (--seed=N): use a fixed random seed for reproducible local games
	bool HasFixedSeed{false};
	int32_t FixedSeed{0};
	// set by ParseCommandLine (--capture-frames=DIR, --capture-interval=N, --capture-mode=world|screen, --capture-at-frames=N,...):
	// save a full-landscape (world) or presented framebuffer (screen) image
	enum class FrameCaptureMode { World, Screen };
	std::string CaptureFramesDir;
	int32_t CaptureInterval{1};
	FrameCaptureMode CaptureMode{FrameCaptureMode::World};
	std::set<int32_t> CaptureAtFrames;
	// set by ParseCommandLine (--debug-actions=SPEC or @FILE):
	// deterministic in-engine actions at render (rN) or game (fN) frames
	struct DebugAction
	{
		bool on_render{false};
		int32_t frame{0};
		std::string verb;
		std::string arg;
		bool done{false};
	};
	std::vector<DebugAction> DebugActions;
	// set by ParseCommandLine (--quit-after-frames=N): quit once the game has run N frames, e.g. for smoke tests
	int32_t QuitAfterFrames{0};
	// set by ParseCommandLine (--save-at-frame=N:path): synchronize and save the game once it has run N frames, e.g. to test resuming savegames
	int32_t SaveAtFrame{0};
	std::string SaveAtFramePath;
	void SaveGameAtSyncPoint();
	void CaptureFrameIfDue();
	void OnBeforePageFlip(class C4Surface *surface) override;

	bool FullScreenMode();
	int GetConfigWidth()  { return (!FullScreenMode()) ? C4Config::Active().Graphics.WindowX : C4Config::Active().Graphics.ResX; }
	int GetConfigHeight() { return (!FullScreenMode()) ? C4Config::Active().Graphics.WindowY : C4Config::Active().Graphics.ResY; }
	
protected:
	enum State { C4AS_None, C4AS_PreInit, C4AS_Startup, C4AS_StartGame, C4AS_Game, C4AS_AfterGame, C4AS_Quit } AppState{C4AS_None};
	std::unique_ptr<C4ApplicationGameTimer> pGameTimer;

	bool DoInit(int argc, char * argv[]) override;
	void ParseCommandLine(int argc, char * argv[]);
	bool PreInit();
	static bool ProcessCallback(const char *szMessage, int iProcess);
	void ApplyResolutionConstraints();

	// set by ParseCommandLine, if neither editor, scenario nor direct join adress has been specified
	int QuitAfterGame{false};
	// set by ParseCommandLine, for installing registration keys
	std::string IncomingKeyfile;
private:
	float UIScale{1.0f};
	float HUDScale{1.0f};
	void UpdateUIScale(unsigned int iXRes, unsigned int iYRes);
	int32_t RenderFrameCounter{0};
	bool InScreenCapture{false};
	std::string PendingScreenCapturePath;
	std::string PendingWorldCapturePath;
	void ParseDebugActions(const char *spec);
	void ExecuteDebugAction(const DebugAction &action, class C4Surface *surface);
	void ProcessGameFrameDebugActions();
	const char *GetAppStateName() const;
	// if set, this mission will be launched next
	std::string NextMission;
	// version information strings
	static const std::string Revision;
	std::unique_ptr<C4Game> pGame;
public:
	C4Game &Game;
};

class C4ApplicationGameTimer : public CStdNotifyProc
{
public:
	C4ApplicationGameTimer();
	~C4ApplicationGameTimer() override;
private:
	using Clock = std::chrono::steady_clock;
	using TimePoint = Clock::time_point;
	using Duration = std::chrono::microseconds;

	uint32_t iGameTickDelay{26};
	bool initialized{false};
	bool lastSimAdvanced{false};
	bool vsyncFallbackActive{false};
	int fastSwapCount{0};
	TimePoint lastTime{};
	Duration simAccumulator{0};
	TimePoint nextRenderTime{};
	TimePoint lastDrawEnd{};
	C4DrawCatchUp drawCatchUp;
	std::atomic<bool> bForceNextTick{false};
#ifdef _WIN32
	UINT winTimerResolution{0};
	HANDLE hWaitableTimer{nullptr};
	std::mutex timerMutex;
	void ArmWaitableTimer(Duration waitUs);
#endif

	Duration DrawFrame(); // returns the time it took
	Duration ComputeWaitDuration() const;
	Duration GetTargetRenderInterval() const;
public:
	void SetGameTickDelay(uint32_t iDelay);
	uint32_t GetGameTickDelay() const { return iGameTickDelay; }
	Duration GetSlowDrawTime() const { return drawCatchUp.GetSlowDrawTime(); }
	void Set();

#ifdef _WIN32
	HANDLE GetEvent() override { return hWaitableTimer ? hWaitableTimer : CStdNotifyProc::GetEvent(); }
#endif
	bool Execute(int iTimeout, pollfd *) override;
	C4TimeMilliseconds GetNextTick(C4TimeMilliseconds tNow) override;
	bool IsLowPriority() override;
};

#endif
