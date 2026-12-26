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
/* Combining consecutive blits into fewer draw calls */

#ifndef INC_C4BlitBatch
#define INC_C4BlitBatch

#include "graphics/C4BltTransform.h"

#include <algorithm>
#include <iterator>
#include <vector>

class C4Surface;

struct C4BlitPart
{
	float fx, fy, fwdt, fhgt; // source rect
	float tx, ty, twdt, thgt; // target rect
};

// Collects modulated blits and draws consecutive ones with the same surface, color and transform together.
// Zoom, clipper, blit mode etc. must not change until Flush, which must also be called before drawing anything else.
// Leaves the blit modulation set to the color of the last blit.
template <class Draw>
class C4BlitBatch
{
public:
	C4BlitBatch(Draw &draw, C4Surface *target, size_t expected_parts) : draw(draw), target(target) { parts.reserve(expected_parts); }

	void Add(C4Surface *new_source, const C4BlitPart &part, uint32_t new_color, const C4BltTransform *new_transform = nullptr)
	{
		const bool same_state = new_source == source && new_color == color && (new_transform != nullptr) == has_transform &&
			(!new_transform || std::equal(std::begin(transform.mat), std::end(transform.mat), new_transform->mat));
		if (!same_state)
		{
			Flush();
			source = new_source;
			color = new_color;
			has_transform = new_transform != nullptr;
			if (new_transform) transform = *new_transform;
		}
		parts.push_back(part);
	}

	void Flush()
	{
		if (parts.empty()) return;
		draw.ActivateBlitModulation(color);
		draw.BlitParts(source, target, parts, has_transform ? &transform : nullptr);
		parts.clear();
	}

private:
	Draw &draw;
	C4Surface *target;
	std::vector<C4BlitPart> parts;
	// Common to all collected parts
	C4Surface *source{nullptr};
	uint32_t color{0};
	bool has_transform{false};
	C4BltTransform transform;
};

#endif // INC_C4BlitBatch
