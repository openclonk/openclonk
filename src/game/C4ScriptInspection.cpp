/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#include "C4Include.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4ScriptInspection.h"

#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "script/C4AulScriptFunc.h"

#include <algorithm>

namespace C4ScriptInspection
{
const C4Def *Find(const C4DefList &definitions, const std::string &id)
{
	// Avoid interning arbitrary names supplied by a client.
	for (const auto &entry : definitions.table)
		if (entry.second && id == entry.second->id.ToString()) return entry.second;
	return nullptr;
}

Definition Inspect(const C4DefList &definitions, const C4Def &definition, const std::string &callback)
{
	Definition result;
	// SourceScripts is the flattened order consumed by the compiler.
	bool after_self = false;
	for (const auto *source : definition.Script.SourceScripts)
	{
		const bool self = source == &definition.Script;
		result.sources.push_back({source->ScriptName, self ? "self" : after_self ? "append" : "include"});
		if (self) after_self = true;
	}
	for (const auto &entry : definitions.table)
	{
		const auto *other = entry.second;
		if (!other || other == &definition) continue;
		const auto &sources = other->Script.SourceScripts;
		if (std::find(sources.begin(), sources.end(), &definition.Script) != sources.end())
			result.dependents.emplace_back(other->id.ToString());
	}
	std::sort(result.dependents.begin(), result.dependents.end());

	if (!callback.empty())
	{
		for (auto *fn = definition.GetFunc(callback.c_str()); fn; )
		{
			const auto *script = fn->SFunc();
			if (!script)
			{
				result.implementations.push_back({"", 0, true});
				break;
			}
			const auto *origin = script->pOrgScript;
			const int line = origin && script->Script ? SGetLine(origin->GetScript(), script->Script) : 0;
			result.implementations.push_back({origin ? origin->ScriptName : "", line, false});
			fn = script->OwnerOverloaded;
		}
	}
	return result;
}

static void CheckDefinition(const C4Def &def, ActionReport &report)
{
	const auto *map = def.GetPropertyPropList(P_ActMap);
	if (!map) return;
	for (auto *key : map->GetSortedProperties(nullptr))
	{
		C4Value value;
		if (!map->GetPropertyByS(key, &value)) continue;
		const auto *action = value.getPropList();
		if (!action) continue;
		// Mirror C4ObjectAction. Only string hooks are dispatched and ~ permits absence.
		for (auto property : {P_StartCall, P_PhaseCall, P_EndCall, P_AbortCall})
		{
			if (property == P_PhaseCall && !action->GetPropertyInt(P_Delay)) continue;
			const auto *hook = action->GetPropertyStr(property);
			if (!hook || hook->GetCStr()[0] == '~') continue;
			++report.checked;
			if (!def.GetFunc(hook->GetCStr()))
				report.missing.push_back({def.id.ToString(), key->GetCStr(),
				                          C4StringTable::Active().P[property].GetCStr(), hook->GetCStr()});
		}
	}
}

ActionReport CheckActions(const C4DefList &definitions, const C4Def *only)
{
	ActionReport report;
	if (only) CheckDefinition(*only, report);
	else
	{
		for (const auto &entry : definitions.table)
			if (entry.second) CheckDefinition(*entry.second, report);
		std::stable_sort(report.missing.begin(), report.missing.end(),
		                 [](const Issue &a, const Issue &b) { return a.definition < b.definition; });
	}
	return report;
}
}
