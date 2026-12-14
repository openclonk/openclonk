// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4SimulationClock.h"
#include "landscape/C4Scenario.h"
#include "landscape/C4Weather.h"

C4Weather::C4Weather()
{
	Default();
}

void C4Weather::Default()
{
	Season=0; YearSpeed=0; SeasonDelay=0;
	Wind=TargetWind=0;
	Temperature=Climate=0;
	TemperatureRange=30;
	NoGamma=true;
}

void C4Weather::Init(const C4SWeather &settings)
{
	// Preserve the synchronized draw order, including constant scenario values.
	Season = settings.StartSeason.Evaluate();
	YearSpeed = settings.YearSpeed.Evaluate();
	Temperature = Climate = 50 - settings.Climate.Evaluate();
	Wind = TargetWind = settings.Wind.Evaluate();
	NoGamma = settings.NoGamma;
}

bool C4Weather::Execute(const C4SimulationClock &clock, const C4SWeather &settings)
{
	bool seasonChanged = false;
	if (!clock.iTick35)
	{
		SeasonDelay += YearSpeed;
		if (SeasonDelay >= 200)
		{
			SeasonDelay = 0;
			if (++Season > settings.StartSeason.Max) Season = settings.StartSeason.Min;
			seasonChanged = true;
		}
		const int32_t target = Climate - fixtoi(Cos(itofix(36 * Season, 10)), TemperatureRange);
		if (Temperature < target) ++Temperature;
		else if (Temperature > target) --Temperature;
	}
	if (!clock.iTick1000)
		TargetWind = settings.Wind.Evaluate();
	if (!clock.iTick10)
		Wind = Clamp<int32_t>(Wind + Sign(TargetWind - Wind), settings.Wind.Min, settings.Wind.Max);
	return seasonChanged;
}
