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

void C4Weather::Init(const C4SWeather &settings, C4RandomStream &stream)
{
	// Preserve the synchronized draw order, including constant scenario values.
	Season = settings.StartSeason.Evaluate(stream);
	YearSpeed = settings.YearSpeed.Evaluate(stream);
	Temperature = Climate = 50 - settings.Climate.Evaluate(stream);
	Wind = TargetWind = settings.Wind.Evaluate(stream);
	NoGamma = settings.NoGamma;
}

int32_t C4Weather::GetTemperature()
{
	return Temperature;
}

void C4Weather::SetWind(int32_t iWind)
{
	Wind=Clamp<int32_t>(iWind,-100,+100);
	TargetWind=Clamp<int32_t>(iWind,-100,+100);
}

void C4Weather::SetTemperature(int32_t iTemperature)
{
	Temperature = Clamp<int32_t>(iTemperature,-100,100);
}

void C4Weather::SetSeason(int32_t iSeason)
{
	Season = Clamp<int32_t>(iSeason,0,100);
}

int32_t C4Weather::GetSeason()
{
	return Season;
}

void C4Weather::SetClimate(int32_t iClimate)
{
	Climate = Clamp<int32_t>(iClimate,-50,+50);
}

int32_t C4Weather::GetClimate()
{
	return Climate;
}

bool C4Weather::Execute(const C4SimulationClock &clock, const C4SWeather &settings, C4RandomStream &stream)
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
		TargetWind = settings.Wind.Evaluate(stream);
	if (!clock.iTick10)
		Wind = Clamp<int32_t>(Wind + Sign(TargetWind - Wind), settings.Wind.Min, settings.Wind.Max);
	return seasonChanged;
}
