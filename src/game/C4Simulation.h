// Distributed under the ISC license. See COPYING.
#pragma once

#include "game/C4SimulationClock.h"
#include "game/C4SimulationTrace.h"
#include "lib/C4Random.h"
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

class C4Simulation
{
public:
	explicit C4Simulation(C4GameParameters &parameters, C4PlayerHost &host, C4Scenario &scenario,
	             C4AulScriptEngine &scripts,
	             C4GameObjects::Lifecycle lifecycle);
	C4Simulation(const C4Simulation &) = delete;
	C4Simulation &operator=(const C4Simulation &) = delete;

	C4Scenario &Scenario;
	C4AulScriptEngine &Scripts;
	C4RandomStream RandomStream;
	C4SimulationTrace Trace;
	C4SimulationClock Clock;
	C4Weather Weather;
	C4MassMoverSet MassMover;
	C4PXSSystem PXS;
	C4DefList Definitions;
	C4MapScriptHost MapScript;
	C4MaterialMap MaterialMap;
	C4TextureMap TextureMap{MaterialMap};
	C4Landscape Landscape;
	C4GameObjects Objects;
	C4PlayerList Players;

	// Synchronous notifications preserve the exact positions of frame bookkeeping,
	// season colour changes and DebugRec markers within the tick.
	struct Hooks
	{
		std::function<void()> frameStarted;
		void (*seasonChanged)(C4Weather &) = nullptr;
		std::function<void(const char (&)[6])> recordBlock;
	};

	C4Object *NewObject(C4PropList *def, C4Object *creator, int32_t owner, C4ObjectInfo *info,
	                    int32_t x, int32_t y, int32_t r, C4Real xdir, C4Real ydir, C4Real rdir,
	                    int32_t con, int32_t controller, bool grow_from_center);

	struct Checkpoint;

	// Generated or bitmap terrain, standalone scripts and selected definition packs.
	// Resolve packs beside materialPath. Pass a fresh world and
	// discard it on failure. Resume requires the same scenario and materials.
	bool LoadScenario(const char *scenarioPath, const char *materialPath, uint32_t seed,
	                  const Checkpoint *resume = nullptr);

	// Between ticks only. Restore into a fresh simulation with matching
	// definitions, textures, linked scripts and joined player identities.
	std::shared_ptr<const Checkpoint> SaveCheckpoint();
	bool RestoreCheckpoint(const Checkpoint &checkpoint);

	// Controls have already been applied. Always advance one frame.
	void Step(const C4SWeather &weather, const Hooks &hooks);

private:
	void ExecuteObjects(const Hooks &hooks);
};
