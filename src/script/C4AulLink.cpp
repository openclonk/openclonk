/*
 * OpenClonk, http://www.openclonk.org
 *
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
// links aul scripts; i.e. resolves includes & appends, etc

#include "C4Include.h"
#include "script/C4Aul.h"
#include "script/C4AulParse.h"

#include <atomic>
#include <exception>
#include <mutex>
#include <numeric>
#include <thread>

#include "game/C4Game.h"
#include "landscape/C4Material.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "script/C4Effect.h"

void C4ScriptHost::DoAppend(C4Def *def)
{
	if (std::find(def->Script.SourceScripts.begin(), def->Script.SourceScripts.end(), this) == def->Script.SourceScripts.end())
	{
		def->Script.SourceScripts.push_back(this);
		if (!Includes.empty())
		{
			Warn("#appendto contains #include");
			// Try to fullfil #include, but it won't work properly: #appendtos
			// are always appended, but #includes are prepended to the script.
			def->Script.Includes.insert(def->Script.Includes.end(), Includes.begin(), Includes.end());
		}

	}
}

// ResolveAppends and ResolveIncludes must be called both
// for each script. ResolveAppends has to be called first!
bool C4ScriptHost::ResolveAppends(C4DefList *rDefs)
{
	// resolve local appends
	if (State != ASS_PREPARSED) return false;
	for (auto & Append : Appends)
	{
		if (Append != "*" || !rDefs)
		{
			C4Def *Def = rDefs ? rDefs->GetByName(Append) : nullptr;
			if (Def)
			{
				DoAppend(Def);
			}
			else
			{
				// save id in buffer because AulWarn will use the buffer of C4IdText
				// to get the id of the object in which the error occurs...
				// (stupid static buffers...)
				Warn("#appendto %s not found", Append.c_str());
			}
		}
		else
		{
			// append to all defs
			for (int i = 0; i < rDefs->GetDefCount(); i++)
			{
				C4Def *pDef = rDefs->GetDef(i);
				if (!pDef) break;
				if (pDef == GetPropList()) continue;
				// append
				DoAppend(pDef);
			}
		}
	}
	return true;
}

bool C4ScriptHost::ResolveIncludes(C4DefList *rDefs)
{
	// Had been preparsed?
	if (State != ASS_PREPARSED) return false;
	// has already been resolved?
	if (IncludesResolved) return true;
	// catch circular includes
	if (Resolving)
	{
		Engine->GetErrorHandler()->OnError(C4AulParseError(this, "Circular include chain detected - ignoring all includes!").what());
		IncludesResolved = true;
		State = ASS_LINKED;
		return false;
	}
	Resolving=true;
	// append all includes to local script
	for (std::list<std::string>::reverse_iterator i = Includes.rbegin(); i != Includes.rend(); ++i)
	{
		C4Def *Def = rDefs ? rDefs->GetByName(*i) : nullptr;
		if (Def)
		{
			// resolve #includes in included script first (#include-chains :( )
			if (!Def->Script.IncludesResolved)
				if (!Def->Script.ResolveIncludes(rDefs))
					continue; // skip this #include

			for (auto s = Def->Script.SourceScripts.rbegin(); s != Def->Script.SourceScripts.rend(); ++s)
			{
				if (std::find(SourceScripts.begin(), SourceScripts.end(), *s) == SourceScripts.end())
					SourceScripts.push_front(*s);
			}
		}
		else
		{
			// save id in buffer because AulWarn will use the buffer of C4IdText
			// to get the id of the object in which the error occurs...
			// (stupid static buffers...)
			Warn("#include %s not found", i->c_str());
		}
	}
	IncludesResolved = true;
	// includes/appends are resolved now (for this script)
	Resolving=false;
	State = ASS_LINKED;
	return true;
}

void C4ScriptHost::UnLink()
{
	C4PropList * p = GetPropList();
	if (p)
	{
		p->C4PropList::Clear();
		p->SetProperty(P_Prototype, C4VPropList(Engine->GetPropList()));
	}

	// Delete cyclic references of owned proplists
	DeleteOwnedPropLists();

	// includes will have to be re-resolved now
	IncludesResolved = false;

	if (State > ASS_PREPARSED) State = ASS_PREPARSED;
}

void C4AulScriptEngine::UnLink()
{
	warnCnt = errCnt = lineCnt = 0;
	LoggedOnce.clear(); // show the messages again after a script has been reloaded

	// Make everything writeable
	GetPropList()->ThawRecursively();
	for (C4ScriptHost *s = Child0; s; s = s->Next)
		s->GetPropList()->ThawRecursively();

	// unlink scripts
	for (C4ScriptHost *s = Child0; s; s = s->Next)
		s->UnLink();
	// Do not clear global variables and constants, because they are registered by the
	// preparser or other parts. Note that keeping those fields means that you cannot delete a global
	// variable or constant at runtime by removing it from the script.
}

void C4AulScriptEngine::QueueDeferredPreparse(C4ScriptHost *host)
{
	if (host)
		DeferredPreparseOrder.push_back(host);
}

void C4AulScriptEngine::RemoveDeferredPreparse(C4ScriptHost *host)
{
	DeferredPreparseOrder.erase(
		std::remove(DeferredPreparseOrder.begin(), DeferredPreparseOrder.end(), host),
		DeferredPreparseOrder.end());
}

void C4AulScriptEngine::FlushDeferredPreparse()
{
	std::vector<C4ScriptHost *> queued;
	queued.swap(DeferredPreparseOrder);

	std::vector<C4ScriptHost *> pending;
	pending.reserve(queued.size());
	for (C4ScriptHost *s : queued)
	{
		if (s && s->DeferredPreparse)
		{
			s->DeferredPreparse = false;
			if (s->BeginPreparse())
				pending.push_back(s);
		}
	}
	// Defensive fallback for any host flagged without queue entry
	for (C4ScriptHost *s = Child0; s; s = s->Next)
	{
		if (s->DeferredPreparse)
		{
			s->DeferredPreparse = false;
			if (s->BeginPreparse())
				pending.push_back(s);
		}
	}
	if (pending.empty())
		return;

	std::vector<std::vector<C4AulDeferredDiagnostic>> diagnostics(pending.size());

	// Schedule largest scripts first so no single giant script creates a worker tail.
	std::vector<size_t> order(pending.size());
	std::iota(order.begin(), order.end(), 0);
	std::sort(order.begin(), order.end(), [&pending](size_t a, size_t b)
	{
		return pending[a]->Script.size() > pending[b]->Script.size();
	});

	const size_t hw = std::max<size_t>(1, std::thread::hardware_concurrency());
	const size_t workers = (pending.size() >= 8) ? std::min<size_t>(hw, pending.size()) : 1;

	if (workers <= 1)
	{
		for (size_t idx : order)
			pending[idx]->ParseAST(&diagnostics[idx]);
	}
	else
	{
		std::atomic<size_t> next_slot{0};
		std::mutex exc_mtx;
		std::exception_ptr first_exc;
		auto worker_fn = [&]()
		{
			for (;;)
			{
				const size_t slot = next_slot.fetch_add(1, std::memory_order_relaxed);
				if (slot >= order.size()) break;
				const size_t idx = order[slot];
				try
				{
					pending[idx]->ParseAST(&diagnostics[idx]);
				}
				catch (...)
				{
					std::lock_guard<std::mutex> lk(exc_mtx);
					if (!first_exc) first_exc = std::current_exception();
					break;
				}
			}
		};

		std::vector<std::thread> threads;
		threads.reserve(workers - 1);
		for (size_t i = 1; i < workers; ++i)
		{
			try
			{
				threads.emplace_back(worker_fn);
			}
			catch (const std::system_error &)
			{
				break;
			}
		}
		worker_fn();
		for (auto &t : threads)
			t.join();
		if (first_exc)
			std::rethrow_exception(first_exc);
	}

	// Replay diagnostics and run C4AulCompiler::Preparse in exact original load order.
	for (size_t i = 0; i < pending.size(); ++i)
	{
		for (const auto &d : diagnostics[i])
		{
			if (d.is_error)
			{
				++errCnt;
				ErrorHandler->OnError(d.message.c_str());
			}
			else
			{
				ErrorHandler->OnWarning(d.message.c_str());
			}
		}
		pending[i]->FinishPreparse();
	}
}

void C4AulScriptEngine::Link(C4DefList *rDefs)
{
	FlushDeferredPreparse();
	try
	{
		// resolve appends
		for (C4ScriptHost *s = Child0; s; s = s->Next)
			s->ResolveAppends(rDefs);

		// resolve includes
		for (C4ScriptHost *s = Child0; s; s = s->Next)
			s->ResolveIncludes(rDefs);

		// parse the scripts to byte code
		for (C4ScriptHost *s = Child0; s; s = s->Next)
			s->Parse();

		if (rDefs)
		{
			rDefs->SortByPriority();
			rDefs->CallEveryDefinition();
		}

		// Done modifying the proplists now
		for (C4ScriptHost *s = Child0; s; s = s->Next)
			s->GetPropList()->FreezeAndMakeStaticRecursively(&s->ownedPropLists);

		GetPropList()->FreezeAndMakeStaticRecursively(&OwnedPropLists);
	}
	catch (C4AulError &err)
	{
		// error??! show it!
		ErrorHandler->OnError(err.what());
	}

	// Set name list for globals (FIXME: is this necessary?)
	C4AulScriptEngine::Active().GlobalNamed.SetNameList(&C4AulScriptEngine::Active().GlobalNamedNames);
}


void C4AulScriptEngine::ReLink(C4DefList *rDefs)
{
	// unlink scripts
	UnLink();

	// unlink defs
	if (rDefs) rDefs->ResetIncludeDependencies();

	// re-link
	Link(rDefs);

	// display state
	LogF("C4AulScriptEngine linked - %d line%s, %d warning%s, %d error%s",
		lineCnt, (lineCnt != 1 ? "s" : ""), warnCnt, (warnCnt != 1 ? "s" : ""), errCnt, (errCnt != 1 ? "s" : ""));

	// adjust global effects
	if (pGlobalEffects) pGlobalEffects->ReAssignAllCallbackFunctions();
	if (C4AulScriptEngine::Active().GameScript.pScenarioEffects) C4AulScriptEngine::Active().GameScript.pScenarioEffects->ReAssignAllCallbackFunctions();
}

bool C4AulScriptEngine::ReloadScript(const char *szScript, const char *szLanguage)
{
	C4ScriptHost * s;
	for (s = Child0; s; s = s->Next)
		if (s->ReloadScript(szScript, szLanguage))
			break;
	return !!s;
}

