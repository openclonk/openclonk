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
#include <vector>

class C4Def;
class C4DefList;

// Snapshots own their data so editor clients can retain results across reloads.
namespace C4ScriptInspection
{
struct Source
{
	std::string path, role;
};

struct Implementation
{
	std::string path;
	int line;
	bool native;
};

struct Definition
{
	std::vector<Source> sources;
	std::vector<std::string> dependents;
	std::vector<Implementation> implementations;
};

struct Issue
{
	std::string definition, action, property, callback;
};

struct ActionReport
{
	int checked = 0;
	std::vector<Issue> missing;
};

const C4Def *Find(const C4DefList &definitions, const std::string &id);
Definition Inspect(const C4DefList &definitions, const C4Def &definition, const std::string &callback);
ActionReport CheckActions(const C4DefList &definitions, const C4Def *only = nullptr);
}
