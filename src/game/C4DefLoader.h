/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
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

#pragma once

#include "object/C4DefLoadContext.h"

#include <optional>
#include <utility>

class C4Def;
class C4Game;
class C4Reloc;

// One synchronous operation. The game owns the registry and receives
// progress and system scripts as each group is loaded.
class C4DefLoader
{
public:
	C4DefLoader(C4Game &game, C4Reloc &reloc, C4DefLoadContext context)
		: game(game), reloc(reloc), context(std::move(context)) {}

	bool LoadScenario();
	bool LoadDropped(const char *filename);
	bool Reload(C4Def &def);

private:
	C4Game &game;
	C4Reloc &reloc;
	C4DefLoadContext context;

	// An empty pack is valid. Failure to open a requested pack is fatal.
	std::optional<int32_t> LoadPack(const char *filename, bool overload, float from, float to);
	int32_t LoadGroup(C4Group &group, bool overload, bool search_message,
	                  float from, float to, bool load_system = true);
};
