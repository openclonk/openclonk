// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4Application.h"

#include "config/C4Config.h"
#include "control/C4GameControl.h"
#include "control/C4Record.h"
#include "game/C4Game.h"
#include "game/C4Simulation.h"
#include "gui/C4MouseControl.h"
#include "landscape/C4Particles.h"
#include "lib/C4Stat.h"
#include "network/C4Network2.h"
#include "network/C4Network2Stats.h"
#include "object/C4Object.h"
#include "player/C4Player.h"

namespace
{
void PrepareRenderInterpolation(C4Simulation &simulation)
{
	// Render-only snapshot; never affects simulation state, serialization, or network sync.
	for (C4Object *obj : simulation.Objects)
	{
		if (obj && obj->Status)
		{
			obj->SaveRenderInterpolationState();
		}
	}
	for (C4Player *plr = simulation.Players.First; plr; plr = plr->Next)
	{
		plr->SaveRenderInterpolationState();
	}
}

void RecordBlock(const char (&name)[6])
{
	AddDbgRec(RCT_Block, name, sizeof(name));
}
}

// Returns true only if a simulation frame advanced. Control processing can
// end the session or start a paused multi-mouse setup before the first tick.
bool C4Application::AdvanceGame()
{
	Game.GameGo = true;
	Network.Execute();

	C4ST_STARTNEW(control, "C4Game::Execute ExecuteControl")
	const bool ready = Control.Prepare();
	C4ST_STOP(control)
	if (!ready || Game.HaltCount || Game.MultiMouse.PausesGame()) return false;

	PrepareRenderInterpolation(Game.Simulation);
	const bool recording = C4Config::Active().General.DebugRec;
	if (recording) Game.Landscape.DoRelights();

	Control.Execute();
	if (!Game.IsRunning) return false;
	Game.MultiMouse.TryStart();
	if (Game.MultiMouse.PausesGame()) return false;

	C4Simulation::Hooks hooks;
	if (recording) hooks.recordBlock = RecordBlock;
	hooks.seasonChanged = [](C4Weather &weather) { weather.SetSeasonGamma(); };
	hooks.frameStarted = [this, recording]
	{
		Game.GameGo = Game.FullSpeed;
		++Game.cFPS;
		Game.TimeGo = true;
		if (Game.Clock.FrameCounter % Game.FrameSkip) Game.DoSkipFrame = true;
		const auto pacing = Control.Ticks(Game.Clock.FrameCounter);
		if (pacing != C4GameControl::Pacing::Normal) Game.GameGo = true;
		if (pacing == C4GameControl::Pacing::CatchUpSkipFrame) Game.DoSkipFrame = true;
		if (Game.GameGo) NextTick();
		if (Game.pNetworkStatistics) Game.pNetworkStatistics->ExecuteFrame();
		if (recording) AddDbgRec(RCT_DbgFrame, &Game.Clock.FrameCounter, sizeof(int32_t));

		// Start render particles before object execution so they can run in parallel.
		Game.Particles.CalculateNextStep();
	};
	Game.Simulation.Step(ScriptEngine, Game.C4S.Weather, hooks);

	if (recording) RecordBlock("MsgEx");
	C4ST_STARTNEW(messages, "C4Game::Execute Messages.Execute")
	Game.Messages.Execute();
	C4ST_STOP(messages)

	if (recording) RecordBlock("Input");
	if (Game.MultiMouse.OwnsGameplay()) Game.MultiMouse.Execute();
	else Game.MouseControl.Execute();

	if (recording) RecordBlock("Misc\0");
	if (!Game.Clock.iTick35 && !Control.isReplay() && !Game.Players.GetCountNotEliminated())
		Game.DoGameOver();
	Control.DoSyncCheck();

	if (Game.GameOver)
	{
		if (!Game.Evaluated) Game.Evaluate();
		if (!Game.GameOverDlgShown) Game.ShowGameOverDlg();
	}
	if (!(Game.Clock.FrameCounter % 1000))
	{
		C4ST_SHOWPARTSTAT(Game.Clock.FrameCounter)
		C4ST_RESETPART
	}
	if (!(Game.Clock.FrameCounter % 1024)) C4PropListScript::CollectCycles();
	if (recording)
	{
		RecordBlock("eGame");
		Game.Landscape.DoRelights();
	}
	return true;
}
