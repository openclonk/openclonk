// OpenClonk, distributed under the ISC license. See COPYING for details.
#pragma once

#include <algorithm>
#include <tuple>
#include <vector>

// Keep the selection policy independent of WGL so driver format lists can
// be replayed on machines without the corresponding graphics hardware.
struct C4PixelFormat
{
	int id, color, depth, stencil, aux, buffers, samples;
	bool rgba, accelerated;
	int red, green, blue, alpha;

	auto Rank(bool legacy) const
	{
		const bool rgb8 = red == 8 && green == 8 && blue == 8;
		return std::make_tuple(!legacy && rgba, !legacy && accelerated,
		                       !legacy && rgb8, !legacy && rgb8 && alpha == 8,
		                       color, depth, -stencil, -aux);
	}
};

inline std::vector<int> ChoosePixelFormats(const std::vector<C4PixelFormat> &formats, bool legacy)
{
	std::vector<const C4PixelFormat *> selected;
	for (const auto &f : formats)
	{
		// Preserve the existing depth restrictions and skip redundant 1x MSAA.
		if (f.color < 16 || f.depth < 16 || f.depth > 24 || (f.buffers == 1 && f.samples == 1))
			continue;
		// The original selector discarded all lower color depths globally.
		if (legacy && !selected.empty())
		{
			if (f.color < selected.front()->color) continue;
			if (f.color > selected.front()->color) selected.clear();
		}
		auto slot = std::find_if(selected.begin(), selected.end(), [&](const C4PixelFormat *other)
		{
			return f.buffers == other->buffers && f.samples == other->samples;
		});
		if (slot == selected.end()) selected.push_back(&f);
		else if (f.Rank(legacy) > (*slot)->Rank(legacy)) *slot = &f;
	}
	std::vector<int> ids;
	for (auto f : selected) ids.push_back(f->id);
	return ids;
}
