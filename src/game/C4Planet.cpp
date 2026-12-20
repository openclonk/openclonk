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

#include "C4Include.h"
#include "game/C4Planet.h"

#include "game/C4Application.h"
#include "game/C4Game.h"
#include "graphics/C4Facet.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4Surface.h"
#include "graphics/C4DrawGL.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Sky.h"

namespace
{
// Estimate the typical surface once per view. A few floating islands,
// shafts or later landscape edits must not change the camera's scale.
float FindSurfaceY(const C4Landscape &land)
{
	constexpr int count = 31;
	int heights[count];
	for (int i = 0; i < count; ++i)
	{
		const int x = (2 * i + 1) * land.GetWidth() / (2 * count);
		int y = 0;
		while (y < land.GetHeight() && !GBackSolid(x, y)) ++y;
		heights[i] = y;
	}
	std::nth_element(heights, heights + count / 2, heights + count);
	const int median = heights[count / 2];
	return median < land.GetHeight() ? float(median) : land.GetHeight() * .5f;
}

float InnerRadius()
{
	const int offset = C4Game::Active().C4S.Landscape.PlanetOffset;
	return offset < 0 ? C4Landscape::Active().GetWidth() * .5f : float(offset);
}
}

float C4Planet::DefaultMinZoom(float limit, int width, int height) const
{
	const float diameter = 2 * (InnerRadius() + C4Landscape::Active().GetHeight());
	return diameter > 0 ? std::min(limit, .8f * std::min(width, height) / diameter) : limit;
}

void C4Planet::WindowToGame(float x, float y, float &gameX, float &gameY) const
{
	geometry.Unproject(x, y, gameX, gameY);
	// Script and editor coordinates belong to the original landscape.
	const float period = C4Landscape::Active().GetWidth();
	gameX = std::fmod(gameX + longitude, period);
	if (gameX < 0) gameX += period;
}

void C4Planet::GameToWindow(float x, float y, float &windowX, float &windowY) const
{
	geometry.Project(C4Landscape::Active().XAxis.DeltaF(longitude, x), y, windowX, windowY);
}

void C4Planet::Configure(const C4TargetFacet &output, C4TargetFacet &source)
{
	const auto &land = C4Landscape::Active();
	if (surfaceY < 0) surfaceY = FindSurfaceY(land);
	longitude = output.TargetX + output.Wdt * .5f;
	geometry.Configure(land.GetWidth(), land.GetHeight(), InnerRadius(), surfaceY,
	                   output.TargetY + output.Hgt * .5f, output.Wdt, output.Hgt, output.Zoom);
	source.Set(nullptr, 0, 0, 2 * geometry.halfWidth, geometry.bottom - geometry.top,
	           longitude - geometry.halfWidth, geometry.top, geometry.sampling, output.ParRefX, output.ParRefY);
}

#ifndef USE_CONSOLE

bool C4Planet::InitShader(C4Shader &shader)
{
	auto &resources = C4Application::Instance().GraphicsResource.Files;
	const auto &file = C4Game::Active().C4S.Landscape.PlanetStars;
	if (!file.empty())
	{
		stars = std::make_unique<C4Surface>();
		if (!stars->LoadAny(C4Game::Active().ScenarioFile, file.c_str(), true, true, C4SF_MipMap | C4SF_Tileable) &&
		    !stars->LoadAny(resources, file.c_str(), true, true, C4SF_MipMap | C4SF_Tileable))
		{
			LogF("WARNING: Could not load PlanetStars '%s'", file.c_str());
			stars.reset();
		}
	}
	const char *uniforms[] = {"scene", "camera", "mapping", "crop", "fades", nullptr};
	return shader.LoadFragmentSlices(&resources, "PlanetShader.glsl") &&
	       shader.Init("Planet", uniforms, nullptr);
}

void C4Planet::Bind(C4ShaderCall &call, const C4TargetFacet &source) const
{
	const auto &land = C4Landscape::Active();
	const auto &settings = C4Game::Active().C4S.Landscape;
	const auto &g = geometry;
	call.SetUniform4f(1, g.width, g.height, g.centerY, 1 / g.zoom);
	call.SetUniform4f(2, g.outer, g.units, g.stretch, land.GetHeight());
	call.SetUniform4f(3, longitude - source.TargetX, -source.TargetY,
	                  source.Zoom / source.Surface->Wdt, source.Zoom / source.Surface->Hgt);
	call.SetUniform2f(4, std::max(0, settings.PlanetOuterFade), std::max(0, settings.PlanetInnerFade));
}

float C4Planet::BackgroundRotation() const
{
	if (!C4Game::Active().C4S.Landscape.PlanetStarsRotate) return 0;
	const float period = C4Landscape::Active().GetWidth();
	return -360.f * std::remainder(longitude, period) / period;
}

void C4Planet::DrawBackground(C4TargetFacet &output) const
{
	auto &draw = *C4Application::Instance().pDraw;
	// Recover integral viewport dimensions after the world/zoom round trip.
	const float width = std::round(geometry.width), height = std::round(geometry.height);
	const auto &settings = C4Game::Active().C4S.Landscape;
	draw.SetZoom(output.X, output.Y, 1);
	draw.DrawBoxDw(output.Surface, output.X, output.Y, output.X + width, output.Y + height, 0xff000000);
	if (stars)
	{
		// Start with the original centre crop, then apply the authored transform
		// in display pixels about the viewport centre, then follow longitude.
		const float scale = std::max(width / stars->Wdt, height / stars->Hgt);
		C4BltTransform transform, script, sampling;
		transform.SetMoveScale(-stars->Wdt * scale * .5f, -stars->Hgt * scale * .5f, scale, scale);
		if (C4Sky::GetTransform(settings.PlanetStarsTransform, script)) transform *= script;
		transform.MoveScale(width * .5f, height * .5f, 1, 1);
		// The projected planet centre moves on jumps and zooms. The sky must not.
		transform.Rotate(BackgroundRotation(), width * .5f, height * .5f);
		sampling.SetAsInv(transform);
		draw.BlitSurfaceTile(stars.get(), output.Surface, output.X, output.Y, width, height, 0, 0, nullptr, &sampling);
	}
	draw.SetZoom(output.X, output.Y, output.Zoom);
}
#endif
