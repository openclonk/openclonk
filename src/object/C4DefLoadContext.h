/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#pragma once

#include <string>

class C4AulScriptEngine;
class C4Config;
class C4FileMonitor;
class C4GroupSet;
class C4IDList;
class C4ImagePreloader;
class C4Language;
class C4SoundSystem;
class C4StringTable;
class StdMeshMatManager;

// Borrowed for one synchronous load or reload. Definitions retain no context.
struct C4DefLoadContext
{
	C4Language &languages;
	std::string language;
	C4SoundSystem &sound;
	StdMeshMatManager &materials;
	C4GroupSet &shader_files;
	C4Config &config;
	C4AulScriptEngine &scripts;
	C4StringTable &strings;
	const C4IDList &skip;
	C4FileMonitor *monitor;
	C4ImagePreloader *preloader;
};
