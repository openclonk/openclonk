/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#include "C4Include.h"
#include "object/C4Def.h"
#include "script/C4Aul.h"
#include "script/C4StringTable.h"

// Both the game and the standalone map editor expose definitions to scripts.
void C4Def::RegisterId(C4AulScriptEngine &engine, C4StringTable &strings)
{
	engine.RegisterGlobalConstant(id.ToString(), C4VPropList(this));
	ParentKeyName = strings.RegString(id.ToString());
}
