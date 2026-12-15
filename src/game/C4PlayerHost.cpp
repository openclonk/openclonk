// Distributed under the ISC license. See COPYING.

#include "C4Include.h"
#include "game/C4PlayerHost.h"
#include "game/C4GameScript.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "control/C4GameControl.h"
#include "control/C4RoundResults.h"
#include "editor/C4Console.h"
#include "game/C4FullScreen.h"
#include "game/C4Viewport.h"
#include "player/C4Player.h"

void C4GamePlayerHost::BroadcastRemoval(int number, int team)
{
	game.GRBroadcast(PSF_RemovePlayer, &C4AulParSet(number, team));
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
