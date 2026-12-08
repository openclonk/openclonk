/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2011-2016, The OpenClonk Team and contributors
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

#include "../../include/c4script/c4script.h"

#include "C4Include.h"

#include "c4group/C4Group.h"
#include "lib/C4Random.h"
#include "object/C4DefList.h"
#include "script/C4Aul.h"
#include "script/C4ScriptHost.h"

/* StandaloneStubs.cpp is shared with mape, which has a real implementation of these */
C4Def* C4DefList::GetByName(const std::string &) {return nullptr;}
C4Def * C4DefList::GetDef(int) {return nullptr;}
int C4DefList::GetDefCount() {return 0;}
void C4DefList::SortByPriority() {}
void C4DefList::CallEveryDefinition() {}
void C4DefList::ResetIncludeDependencies() {}

static void InitializeC4Script(C4AulScriptEngine &engine)
{
	InitCoreFunctionMap(&engine);

	// Seed PRNG
	FixedRandom(time(nullptr));
}

static void ClearC4Script(C4AulScriptEngine &engine)
{
	engine.GameScript.Clear();
	engine.Clear();
}

static C4Value RunLoadedC4Script(C4AulScriptEngine &engine)
{
	// Link script engine (resolve includes/appends, generate code)
	engine.Link(nullptr);

	C4Value result = engine.GameScript.Call("Main");
	return result;
}

static int RunFile(const char * filename, bool checkOnly)
{
	C4StringTable strings;
	C4AulScriptEngine engine;
	C4Group File;
	if (!File.Open(GetWorkingDirectory()))
	{
		fprintf(stderr, "Open failed: %s\n", File.GetError());
		return 1;
	}

	// get scripts
	std::string fn;
	File.ResetSearch();
	if (!File.FindNextEntry(filename, &fn))
	{
		fprintf(stderr, "FindNextEntry failed: %s\n", File.GetError());
		return 1;
	}

	InitializeC4Script(engine);
	engine.GameScript.Load(File, fn.c_str(), nullptr, nullptr);
	if (!checkOnly)
		RunLoadedC4Script(engine);
	// Clear resets the diagnostic counters; preserve the result first.
	const int errors = engine.errCnt;
	ClearC4Script(engine);
	return errors;
}

static int RunString(const char *script, bool checkOnly)
{
	C4StringTable strings;
	C4AulScriptEngine engine;
	InitializeC4Script(engine);
	engine.GameScript.LoadData("<memory>", script, nullptr);
	if (!checkOnly)
		RunLoadedC4Script(engine);
	// Clear resets the diagnostic counters; preserve the result first.
	const int errors = engine.errCnt;
	ClearC4Script(engine);
	return errors;
}


int c4s_runfile(const char *filename) { return RunFile(filename, false); }
int c4s_runstring(const char *script) { return RunString(script, false); }

int c4s_checkfile(const char *filename) { return RunFile(filename, true); }
int c4s_checkstring(const char *script) { return RunString(script, true); }
