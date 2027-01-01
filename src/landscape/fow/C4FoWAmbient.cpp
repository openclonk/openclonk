/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2014-2016, The OpenClonk Team and contributors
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
#include "landscape/C4Landscape.h"
#include "game/C4Application.h"
#include "C4ForbidLibraryCompilation.h"
#include "landscape/fow/C4FoWAmbient.h"
#include "landscape/fow/C4FoW.h"
#include "lib/StdColors.h"
#include "graphics/C4Draw.h"
#ifndef USE_CONSOLE
#include "graphics/C4GL.h"
#endif

C4FoWAmbient::C4FoWAmbient() = default;

C4FoWAmbient::~C4FoWAmbient()
{
	Clear();
}

void C4FoWAmbient::Clear()
{
#ifndef USE_CONSOLE
	if(Tex != 0) glDeleteTextures(1, &Tex);
	Tex = 0;
#endif
	Map.Clear();
	SizeX = SizeY = 0;
	LandscapeX = LandscapeY = 0;
	Brightness = 1.;
	Color = 0xffffffffu;
	ColorRGB = {1.0f, 1.0f, 1.0f};
}

void C4FoWAmbient::CreateFromLandscape(const C4Landscape& landscape, double resolution, double radius, double full_coverage)
{
	assert(resolution >= 1.);
	assert(radius >= 1.);
	assert(full_coverage > 0 && full_coverage <= 1.);

	// Clear old map
	Clear();

	// Number of zoomed pixels
	LandscapeX = landscape.GetWidth();
	LandscapeY = landscape.GetHeight();
	SizeX = std::min<unsigned int>(static_cast<unsigned int>(ceil(LandscapeX / resolution)), C4Application::Instance().pDraw->MaxTexSize);
	SizeY = std::min<unsigned int>(static_cast<unsigned int>(ceil(LandscapeY / resolution)), C4Application::Instance().pDraw->MaxTexSize);

#ifndef USE_CONSOLE
	glGenTextures(1, &Tex);
	glBindTexture(GL_TEXTURE_2D, Tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, C4Landscape::Active().XAxis.period ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, C4Landscape::Active().YAxis.period ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	// Dark like the new map, which only reports changes
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, SizeX, SizeY, 0, GL_RED, GL_FLOAT, std::vector<float>(static_cast<size_t>(SizeX) * SizeY).data());

	const C4TimeMilliseconds begin = C4TimeMilliseconds::Now();
	Map.Init(LandscapeX, LandscapeY, SizeX, SizeY, landscape.XAxis.period, landscape.YAxis.period, radius, full_coverage);
	UpdateFromLandscape(landscape, C4Rect(0, 0, landscape.GetWidth(), landscape.GetHeight()));
	uint32_t dt = C4TimeMilliseconds::Now() - begin;
	LogF("Created %ux%u ambient map in %g secs", SizeX, SizeY, dt / 1000.);
#endif
}

void C4FoWAmbient::UpdateFromLandscape(const C4Landscape& landscape, const C4Rect& update)
{
#ifndef USE_CONSOLE
	assert(Tex != 0);

	Map.Update(update,
		[&landscape](int32_t x, int32_t y) { return landscape._GetLight(x, y); },
		[this](const C4Rect &texels, const std::vector<float> &intensities)
		{
			glBindTexture(GL_TEXTURE_2D, Tex);
			glTexSubImage2D(GL_TEXTURE_2D, 0, texels.x, texels.y, texels.Wdt, texels.Hgt, GL_RED, GL_FLOAT, intensities.data());
		});
#endif
}

void C4FoWAmbient::GetFragTransform(const FLOAT_RECT& vpRect, const C4Rect& clipRect, const C4Rect& outRect, float ambientTransform[6]) const
{
	C4FragTransform trans;
	// Invert Y coordinate
	trans.Scale(1, -1);
	trans.Translate(0, outRect.Hgt);
	// Clip offset
	trans.Translate(-clipRect.x, -clipRect.y);
	// Clip normalization (0,0 -> 1,1)
	trans.Scale(1.0f / clipRect.Wdt, 1.0f / clipRect.Hgt);
	// Viewport normalization
	trans.Scale(vpRect.right - vpRect.left, vpRect.bottom - vpRect.top);
	// Viewport offset
	trans.Translate(vpRect.left, vpRect.top);
	// Landscape normalization
	trans.Scale(1.0f / LandscapeX, 1.0f / LandscapeY);

	// Extract matrix
	trans.Get2x3(ambientTransform);
}

void C4FoWAmbient::SetColor(uint32_t color)
{
	Color = color;
	const float r = GetRedValue(color) / 255.0f;
	const float g = GetGreenValue(color) / 255.0f;
	const float b = GetBlueValue(color) / 255.0f;

	// Maximize color, so that dark colors will not be desaturated after normalization
	const float max_c = std::max(r, std::max(g, b));
	if (max_c > 0.0f)
	{
		ColorRGB = {r / max_c, g / max_c, b / max_c};
	}
	else
	{
		ColorRGB = {1.0f, 1.0f, 1.0f};
	}
}
