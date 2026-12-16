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
	float outer{}, units{}, stretch{};
	float halfWidth{}, top{}, bottom{}, sampling{};

	void Configure(float mapWidth, float mapHeight, float inner, float surfaceY, float focusY,
	               float viewWidth, float viewHeight, float scale)
	{
		constexpr float pi = 3.14159265358979323846f;
		outer = inner + mapHeight;
		units = mapWidth / (2 * pi);
		zoom = scale;
		width = viewWidth * zoom;
		height = viewHeight * zoom;
		const float radius = outer - std::clamp(focusY, 0.f, mapHeight);

		const float surface = std::max(1.f, outer - surfaceY);
		// Allow an atmosphere up to 40% of the surface radius. Keep the
		// camera on the player until 40% of the disk fits, then ease into
		// orbit, leaving a 5% margin above and below the visible disk.
		const float rim = std::min(outer, surface * 1.4f);
		const float follow = 1 - SmoothStep(.4f, 1.f, .45f * viewHeight / rim);

		// Frame the visible planet even if the map includes a lot of empty
		// space. Keep a high-flying focus within the central 80% of the view.
		const float distance = std::max(radius * follow, radius - viewHeight * .4f);
		centerY = height * .5f + distance * zoom;

		// Every point on a vertical line must have the same longitude.
		// Calibrate one angular scale for the entire view. Surface jumps
		// only translate the scene. Once the lower edge clears the rim,
		// ease towards the flight radius to keep distant objects in scale.
		const float low = distance - viewHeight * .5f;
		const float flight = SmoothStep(rim, rim + .5f * surface, low);
		const float reference = surface + (radius - surface) * flight;
		stretch = 1 + (reference / units - 1) * follow;

		// Bound the visible annular sector, padded for bilinear filtering.
		// The widest angle is at a lower corner, or where the bottom of
		// the screen meets the inner circle when part of the core is visible.
		float angle = pi;
		if (low > 0) angle = std::atan2(viewWidth * .5f, low);
		else if (low > -inner) angle = std::acos(low / inner);
		const float pad = std::min(.5f * mapWidth, 2 / zoom);
		const float farthest = std::min(outer, std::hypot(viewWidth * .5f, centerY / zoom));
		halfWidth = std::min(.5f * mapWidth, units * ScaleAngle(angle, stretch)) + pad;
		top = std::max(0.f, outer - farthest - pad);
		bottom = std::min(mapHeight, outer - std::max(0.f, low) + pad);
		sampling = zoom * std::max(1.f, farthest / (units * stretch));
	}

	void Unproject(float x, float y, float &dx, float &worldY) const
	{
		const float right = x - width * .5f, up = centerY - y;
		const float radius = std::hypot(right, up) / zoom;
		dx = units * ScaleAngle(std::atan2(right, up), stretch);
		worldY = outer - radius;
	}

	void Project(float dx, float worldY, float &x, float &y) const
	{
		const float angle = ScaleAngle(dx / units, 1 / stretch);
		const float radius = (outer - worldY) * zoom;
		x = width * .5f + radius * std::sin(angle);
		y = centerY - radius * std::cos(angle);
	}

private:
	static float SmoothStep(float start, float end, float value)
	{
		const float t = std::clamp((value - start) / (end - start), 0.f, 1.f);
		return t * t * (3 - 2 * t);
	}

	// The half-angle transform has derivative 'scale' at zero while
	// preserving a complete revolution and continuity at the antipode.
	static float ScaleAngle(float angle, float scale)
	{
		return 2 * std::atan2(scale * std::sin(angle * .5f), std::cos(angle * .5f));
	}
};

#endif
