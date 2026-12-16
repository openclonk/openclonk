// Distributed under the ISC license. See COPYING.
#pragma once

#include "game/C4SimulationClock.h"
#include "landscape/C4Weather.h"
#include "script/C4AulDefFunc.h"

// Both the game and standalone simulation tests register the same native
// functions. The host refreshes the display synchronously after a change.
inline void InitSimulationFunctions(C4AulScriptEngine &scripts, const C4SimulationClock &clock,
                                    C4Weather &weather, void (*refresh)(C4Weather &) = nullptr)
{
	auto scope = scripts.Activate();
	auto *p = scripts.GetPropList();
	AddBoundFunc(p, "FrameCounter", [&clock](C4PropList *) -> long { return clock.FrameCounter; });
	AddBoundFunc<long>(p, "SetWind", [&weather](C4PropList *, long wind) { weather.SetWind(wind); });
	AddBoundFunc(p, "GetTemperature", [&weather](C4PropList *) -> long { return weather.GetTemperature(); });
	AddBoundFunc(p, "GetSeason", [&weather](C4PropList *) -> long { return weather.GetSeason(); });
	AddBoundFunc(p, "GetClimate", [&weather](C4PropList *) -> long { return weather.GetClimate(); });

	auto setter = [p, &weather, refresh](const char *name, void (C4Weather::*set)(int32_t))
	{
		AddBoundFunc<long>(p, name, [&weather, refresh, set](C4PropList *, long value)
		{
			(weather.*set)(value);
			if (refresh) refresh(weather);
		});
	};
	setter("SetTemperature", &C4Weather::SetTemperature);
	setter("SetSeason", &C4Weather::SetSeason);
	setter("SetClimate", &C4Weather::SetClimate);
}
