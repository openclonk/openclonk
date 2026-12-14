// Distributed under the ISC license. See COPYING.
#pragma once

#include "game/C4SimulationClock.h"
#include "landscape/C4MapScript.h"
#include "landscape/C4MassMover.h"
#include "landscape/C4Material.h"
#include "landscape/C4PXS.h"
#include "landscape/C4Texture.h"
#include "landscape/C4Weather.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "player/C4PlayerList.h"

#include <functional>

class C4SWeather;
class C4ObjectPresentation;
class C4TransferZones;

class C4Simulation
{
public:
	explicit C4Simulation(C4GameParameters &parameters, C4PlayerHost &host,
	             C4GameObjects::ClearPointersCallback clear_pointers);
	C4Simulation(const C4Simulation &) = delete;
	C4Simulation &operator=(const C4Simulation &) = delete;

	C4SimulationClock Clock;
	bool ResortAnyObject = false;
	C4Weather Weather;
	C4MassMoverSet MassMover;
	C4PXSSystem PXS;
	C4DefList Definitions;
	C4MapScriptHost MapScript;
	C4MaterialMap MaterialMap;
	C4TextureMap TextureMap;
	C4Landscape Landscape;
	C4GameObjects Objects;
	C4PlayerList Players;

	// Synchronous notifications preserve the exact positions of frame bookkeeping,
	// season colour changes and DebugRec markers within the tick.
	struct Hooks
	{
		std::function<void()> frameStarted;
		void (*seasonChanged)(C4Weather &) = nullptr;
		void (*recordBlock)(const char (&)[6]) = nullptr;
	};

	void ClearPointers(C4Object &object, C4AulScriptEngine &scripts, C4TransferZones &zones,
	                   C4ObjectPresentation &presentation);

	// Controls have already been applied. Always advance one frame.
	void Step(C4AulScriptEngine &scripts, const C4SWeather &weather, const Hooks &hooks);

private:
	void ExecuteObjects(const Hooks &hooks);
};
