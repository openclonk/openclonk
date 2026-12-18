// Distributed under the ISC license. See COPYING.

#include "C4Include.h"
#include "game/C4PlayerHost.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "control/C4GameControl.h"
#include "control/C4RoundResults.h"
#include "editor/C4Console.h"
#include "game/C4FullScreen.h"
#include "game/C4Viewport.h"
#include "player/C4Player.h"

std::unique_ptr<C4MainMenu> C4GamePlayerHost::CreateMenu()
{
	return std::make_unique<C4MainMenu>();
}

C4PlayerControlDefs &C4GamePlayerHost::ControlDefs()
{
	return game.PlayerControlDefs;
}

C4Network2Stats *C4GamePlayerHost::Statistics() const
{
	return game.pNetworkStatistics.get();
}

void C4GamePlayerHost::SetSoundModifier(int number, C4PropList *modifier)
{
	auto &modifiers = app.SoundSystem.Modifiers;
	modifiers.SetGlobalModifier(modifier ? modifiers.Get(modifier, true) : nullptr, number);
}

void C4GamePlayerHost::LogJoinFailure(JoinFailure reason, int max_players)
{
	switch (reason)
	{
	case JoinFailure::Full: LogF(LoadResStr("IDS_PRC_TOOMANYPLRS"), max_players); break;
	case JoinFailure::FileInUse: Log(LoadResStr("IDS_PRC_PLRFILEINUSE")); break;
	case JoinFailure::Initialization: Log(LoadResStr("IDS_PRC_JOINFAIL")); break;
	}
}

void C4GamePlayerHost::LogJoin(const char *name, bool scenario_init)
{
	LogF(LoadResStr(scenario_init ? "IDS_PRC_JOINPLR" : "IDS_PRC_RECREATE"), name);
}

void C4GamePlayerHost::Pause()
{
	game.Pause();
}

void C4GamePlayerHost::PlayerJoinFinished()
{
	game.OnPlayerJoinFinished();
}

int C4GamePlayerHost::StartupPlayerCount() const
{
	return game.StartupPlayerCount;
}

int C4GamePlayerHost::GameTime() const
{
	return game.Time;
}

void C4GamePlayerHost::EvaluatePlayer(C4Player &player)
{
	game.RoundResults.EvaluatePlayer(&player);
}

void C4GamePlayerHost::PlayerUnlinked(int id)
{
	game.MultiMouse.PlayerRemoved(id);
}

void C4GamePlayerHost::CloseViewports(int number, bool no_calls)
{
	app.Viewports.CloseViewport(number, no_calls);
	app.FullScreen.ViewportCheck();
}

void C4GamePlayerHost::RefreshMenus()
{
	app.Console.UpdateMenus();
}

bool C4GamePlayerHost::NetworkEnabled() const
{
	return app.Network.isEnabled();
}

bool C4GamePlayerHost::IsControlReplay() const
{
	return app.Control.isReplay();
}
