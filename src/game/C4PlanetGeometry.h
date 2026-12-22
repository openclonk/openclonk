/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

#ifndef INC_C4PlanetGeometry
#define INC_C4PlanetGeometry

#include <algorithm>
#include <cmath>

// Local longitude is measured in landscape pixels from the camera meridian.
// Screen coordinates are relative to the viewport, independent of GUI zoom.
struct C4PlanetGeometry
{
	float width{}, height{}, centerY{}, zoom{};
	float referenceY{}, units{};
	float halfWidth{}, top{}, bottom{}, sampling{};

	// At radius r, a horizontal pixel spans r / units. Matching the
	// radial derivative to that scale gives an exponential radius.
	// Store the altitude of unit scale to avoid exponentiating mapHeight.
	float Radius(float worldY) const
	{
		return units * std::exp(std::clamp((referenceY - worldY) / units, -40.f, 40.f));
	}

	float WorldY(float radius) const
	{
		return referenceY - units * std::log(std::max(radius / units, 1e-30f));
	}

	void Configure(float mapWidth, float mapHeight, float inner, float surfaceY, float focusY,
	               float viewWidth, float viewHeight, float scale)
	{
		constexpr float pi = 3.14159265358979323846f;
		units = mapWidth / (2 * pi);
		zoom = scale;
		width = viewWidth * zoom;
		height = viewHeight * zoom;
		const float focus = std::clamp(focusY, 0.f, mapHeight);
		// In close views a surface pixel has the requested game zoom.
		// At orbital zoom use the configured core radius. A zero offset
		// has no finite logarithm, so retain the surface calibration.
		const float coreReference = inner > 0 ? mapHeight + units * std::log(inner / units) : surfaceY;
		// Spread magnification over enough zoom steps that zooming out
		// never enlarges a planet with a large authored core.
		const float adjustment = (coreReference - surfaceY) / units;
		const float transition = 1.f + 1.5f * std::max(adjustment, 0.f);
		const float blend = SmoothStep(0.f, transition, std::log(viewHeight / units));
		referenceY = surfaceY + blend * (coreReference - surfaceY);

		// Keep one scale for the entire disk. Only track the focus scale
		// in deep space, where exponential magnification would be unbounded.
		const float flight = SmoothStep(.6f, 1.2f, (surfaceY - focus) / units);
		referenceY += flight * (focus - referenceY);
		// Deep-space focus must remain centred even when the surface is tiny.
		const float rim = 1.4f * std::max(units * flight, Radius(surfaceY));
		const float orbit = SmoothStep(.4f, 1.f, .45f * viewHeight / rim);
		const float radius = Radius(focus);
		const float distance = std::max(radius * (1 - orbit), radius - viewHeight * .4f);
		centerY = height * .5f + distance * zoom;

		// Bound the visible annular sector. Invert both radial limits
		// before padding in landscape pixels, including the far meridian.
		const float low = distance - viewHeight * .5f;
		const float core = Radius(mapHeight);
		float angle = pi;
		if (low > 0) angle = std::atan2(viewWidth * .5f, low);
		else if (low > -core) angle = std::acos(low / core);
		const float farthest = std::min(Radius(0), std::hypot(viewWidth * .5f, centerY / zoom));
		sampling = zoom * farthest / units;
		const float pad = std::min(.5f * mapWidth, 2 / sampling);
		halfWidth = units * angle + pad;
		top = std::max(0.f, WorldY(farthest) - pad);
		bottom = std::min(mapHeight, WorldY(std::max(low, core)) + pad);
	}

	void Unproject(float x, float y, float &dx, float &worldY) const
	{
		const float right = x - width * .5f, up = centerY - y;
		dx = units * std::atan2(right, up);
		worldY = WorldY(std::hypot(right, up) / zoom);
	}

	void Project(float dx, float worldY, float &x, float &y) const
	{
		const float angle = dx / units;
		const float radius = Radius(worldY) * zoom;
		x = width * .5f + radius * std::sin(angle);
		y = centerY - radius * std::cos(angle);
	}

private:
	static float SmoothStep(float start, float end, float value)
	{
		const float t = std::clamp((value - start) / (end - start), 0.f, 1.f);
		return t * t * (3 - 2 * t);
	}
};

#endif
