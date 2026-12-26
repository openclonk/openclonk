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
#include "landscape/fow/C4FoWAmbientMap.h"

#include <cmath>

void C4FoWAmbientMap::Clear()
{
	*this = C4FoWAmbientMap();
}

void C4FoWAmbientMap::Axis::Init(int32_t length, int32_t size, int32_t margin, bool wrap)
{
	const double zoom = static_cast<double>(length) / size;
	samples.clear();
	samples.reserve(size + 2 * margin);
	runs.assign(1, 0);
	for (int32_t i = -margin; i < size + margin; ++i)
	{
		int32_t pos = static_cast<int32_t>(std::floor((i + 0.5) * zoom));
		if (wrap) pos = (pos % length + length) % length;
		pos = Clamp(pos, 0, length - 1);
		if (!samples.empty() && pos < samples.back()) runs.push_back(samples.size());
		samples.push_back(pos);
	}
	runs.push_back(samples.size());
}

void C4FoWAmbientMap::Init(int32_t landscape_wdt, int32_t landscape_hgt, int32_t size_x, int32_t size_y,
                           bool wrap_x, bool wrap_y, double radius, double full_coverage)
{
	SizeX = size_x;
	SizeY = size_y;
	// Zoomed radius
	const double zoom_x = static_cast<double>(landscape_wdt) / size_x;
	const double zoom_y = static_cast<double>(landscape_hgt) / size_y;
	const double R = radius / sqrt(zoom_x * zoom_y);
	Margin = static_cast<int32_t>(R);
	Pitch = SizeX + 2 * Margin;
	CellsX.Init(landscape_wdt, size_x, Margin, wrap_x);
	CellsY.Init(landscape_hgt, size_y, Margin, wrap_y);
	Cells.assign(static_cast<size_t>(Pitch) * (SizeY + 2 * Margin), 0);

	// The light of a cell decreases with the distance
	Circle.clear();
	const auto add = [this](int32_t x, int32_t y, double weight)
	{
		Circle.push_back({ static_cast<ptrdiff_t>(y) * Pitch + x, weight });
	};
	for (int32_t y = 1; y <= Margin; ++y)
	{
		// quarter circle
		const int32_t max_x = static_cast<int32_t>(sqrt(R * R - y * y));
		for (int32_t x = 1; x <= max_x; ++x)
		{
			const double weight = 1. / sqrt(x * x + y * y);
			add(x, y, weight);
			add(x, -y, weight);
			add(-x, -y, weight);
			add(-x, y, weight);
		}
		// Vertical/Horizontal lines
		const double weight = 1. / y;
		add(y, 0, weight);
		add(-y, 0, weight);
		add(0, y, weight);
		add(0, -y, weight);
	}
	// Central pix
	add(0, 0, 2 * sqrt(M_PI)); // int_0^2pi int_0^1/sqrt(pi) 1/r dr r dphi

	// Normalization factor with the full circle
	// The analytic result is 2*R*M_PI, and this number is typically close to it
	double full_circle = 0.;
	for (const Contribution &c : Circle) full_circle += c.weight;
	FullIntensity = full_circle * full_coverage;
}

std::vector<float> C4FoWAmbientMap::Calculate(const C4Rect &texels) const
{
	std::vector<float> intensities;
	intensities.reserve(static_cast<size_t>(texels.Wdt) * texels.Hgt);
	for (int32_t y = texels.y; y < texels.y + texels.Hgt; ++y)
	{
		const uint8_t *cell = &Cells[static_cast<size_t>(y + Margin) * Pitch + texels.x + Margin];
		for (int32_t x = 0; x < texels.Wdt; ++x, ++cell)
		{
			double sum = 0.;
			for (const Contribution &c : Circle) sum += cell[c.offset] * c.weight;
			intensities.push_back(static_cast<float>(std::min(sum / FullIntensity, 1.0)));
		}
	}
	return intensities;
}
