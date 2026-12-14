// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4Simulation.h"

#include "game/C4ObjectPresentation.h"
#include "landscape/C4TransferZone.h"
#include "lib/C4Stat.h"
#include "object/C4Command.h"
#include "script/C4AulExec.h"
#include "object/C4Object.h"
#include "script/C4Effect.h"

C4Simulation::C4Simulation(C4GameParameters &parameters, C4PlayerHost &host,
	             C4GameObjects::ClearPointersCallback clear_pointers)
	: Objects(Landscape, std::move(clear_pointers)), Players(Objects, parameters, host)
{
	MaterialMap.pPXS = &PXS;
}

void C4Simulation::ClearPointers(C4Object &object, C4AulScriptEngine &scripts, C4TransferZones &zones,
                                 C4ObjectPresentation &presentation)
{
	scripts.AulExec.ClearPointers(&object);
	Objects.ForeObjects.ClearPointers(&object);
	if (object.handles.HasGeneration())
	{
		// Targeted messages release script values while the handle still resolves.
		presentation.ClearMessages(object);
		object.handles.Invalidate();
	}
	for (auto *command = object.Command; command; command = command->Next)
		command->cObj = nullptr;

	Objects.ClearObjectReferences(&object);
	presentation.ClearSound(object);
	Players.ClearPointers(&object);
	presentation.ClearInputAndUI(object);
	zones.ClearPointers(&object);
	if (scripts.pGlobalEffects) scripts.pGlobalEffects->ClearPointers(&object);
	if (scripts.GameScript.pScenarioEffects) scripts.GameScript.pScenarioEffects->ClearPointers(&object);
	presentation.RemoveLight(object);
}

void C4Simulation::Step(C4AulScriptEngine &scripts, const C4SWeather &weather, const Hooks &hooks)
{
	if (hooks.recordBlock) hooks.recordBlock("Ticks");
	Clock.Advance();
	if (hooks.frameStarted) hooks.frameStarted();

	// Keep the order and six-byte block names compatible with existing DebugRec files.
	C4ST_STARTNEW(objects, "C4Game::Execute ExecObjects")
	ExecuteObjects(hooks);
	C4ST_STOP(objects)

	if (hooks.recordBlock) hooks.recordBlock("GEEx\0");
	C4ST_STARTNEW(effects, "C4Game::Execute pGlobalEffects->Execute")
	C4Effect::Execute(&scripts.pGlobalEffects);
	C4Effect::Execute(&scripts.GameScript.pScenarioEffects);
	C4ST_STOP(effects)

	if (hooks.recordBlock) hooks.recordBlock("PXSEx");
	C4ST_STARTNEW(pxs, "C4Game::Execute PXS.Execute")
	PXS.Execute(Landscape, MaterialMap, Weather);
	C4ST_STOP(pxs)

	if (hooks.recordBlock) hooks.recordBlock("MMvEx");
	C4ST_STARTNEW(movers, "C4Game::Execute MassMover.Execute")
	MassMover.Execute();
	C4ST_STOP(movers)

	if (hooks.recordBlock) hooks.recordBlock("WtrEx");
	C4ST_STARTNEW(weatherStat, "C4Game::Execute Weather.Execute")
	if (Weather.Execute(Clock, weather) && hooks.seasonChanged)
		hooks.seasonChanged(Weather);
	C4ST_STOP(weatherStat)

	if (hooks.recordBlock) hooks.recordBlock("LdsEx");
	C4ST_STARTNEW(landscape, "C4Game::Execute Landscape.Execute")
	Landscape.Execute();
	C4ST_STOP(landscape)

	if (hooks.recordBlock) hooks.recordBlock("PlrEx");
	C4ST_STARTNEW(players, "C4Game::Execute Players.Execute")
	Players.Execute();
	C4ST_STOP(players)
}

void C4Simulation::ExecuteObjects(const Hooks &hooks)
{
	if (hooks.recordBlock) hooks.recordBlock("ObjEx");

	// Reverse traversal is part of the synchronized execution order.
	for (C4Object *obj : Objects.reverse())
	{
		if (!obj) continue;
		if (obj->Status)
			obj->Execute();
		else if (obj->RemovalDelay > 0)
			--obj->RemovalDelay;
	}

	if (hooks.recordBlock) hooks.recordBlock("ObjCC");

	// Cross check objects
	Objects.CrossCheck(!Clock.iTick3);

	if (hooks.recordBlock) hooks.recordBlock("ObjRs");

	// Resort
	if (ResortAnyObject)
	{
		ResortAnyObject = false;
		Objects.ResortUnsorted();
	}

	if (hooks.recordBlock) hooks.recordBlock("ObjRm");

	// Removal
	if (!Clock.iTick255)
	{
		Objects.RemoveDeletedObjects();
	}
}
