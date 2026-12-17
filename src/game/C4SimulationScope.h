// Distributed under the ISC license. See COPYING.
#pragma once

#include "game/C4Simulation.h"
#include "script/C4Aul.h"

// Keep legacy callbacks bound to the same world during a tick and while
// serializing or rebuilding objects. Nested operations restore their caller.
struct SimulationScope
{
	decltype(std::declval<C4AulScriptEngine &>().Activate()) scripts;
	decltype(std::declval<C4MaterialMap &>().Activate()) materials;
	decltype(std::declval<C4TextureMap &>().Activate()) textures;
	decltype(std::declval<C4Landscape &>().Activate()) landscape;
	C4RandomScope random;

	explicit SimulationScope(C4Simulation &sim)
		: scripts(sim.Scripts.Activate()), materials(sim.MaterialMap.Activate()),
		  textures(sim.TextureMap.Activate()), landscape(sim.Landscape.Activate()), random(sim.RandomStream) {}
};
