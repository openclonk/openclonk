/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2013, The OpenClonk Team and contributors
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

#include <C4Include.h>
#include "c4group/C4Language.h"
#include "script/C4Aul.h"
#include "script/C4AulExec.h"

#include <gtest/gtest.h>

TEST(DirectExecTest, SanityTests)
{
	C4StringTable Strings;
	C4AulScriptEngine ScriptEngine;
	C4Value rVal(ScriptEngine.AulExec.DirectExec(nullptr, "5*8", "unit test script", false, nullptr));
	EXPECT_EQ(rVal, C4Value(5*8));
}

TEST(DirectExecTest, NestedEnginesKeepGlobalsAndRestoreTheCaller)
{
	C4StringTable strings;
	C4AulScriptEngine first;
	first.GlobalNamedNames.AddName("counter");
	first.GlobalNamed["counter"] = C4Value(10);
	first.RegisterGlobalConstant("Increment", C4Value(2));
	C4AulScriptFunc callback(first.GetPropList(), nullptr, "Bump", "counter += Increment");
	callback.ParseDirectExecStatement(&first);

	C4AulScriptEngine second;
	second.GlobalNamedNames.AddName("counter");
	second.GlobalNamed["counter"] = C4Value(100);
	second.RegisterGlobalConstant("Increment", C4Value(7));
	first.AulExec.traceDirectExec = [&](const char *, int32_t)
	{
		EXPECT_EQ(&first, &C4AulScriptEngine::Active());
		EXPECT_EQ(C4Value(107), second.AulExec.DirectExec(nullptr, "counter += Increment", "nested"));
		EXPECT_EQ(&first, &C4AulScriptEngine::Active());
	};
	EXPECT_EQ(C4Value(12), first.AulExec.DirectExec(nullptr, "counter += Increment", "outer"));
	EXPECT_EQ(&second, &C4AulScriptEngine::Active());
	C4AulParSet args;
	EXPECT_EQ(C4Value(14), callback.Exec(nullptr, args.Par, true));
	EXPECT_EQ(C4Value(14), first.GlobalNamed["counter"]);
	EXPECT_EQ(C4Value(107), second.GlobalNamed["counter"]);
	EXPECT_EQ(&second, &C4AulScriptEngine::Active());
	EXPECT_EQ(0, first.AulExec.GetContextDepth());
	EXPECT_EQ(0, second.AulExec.GetContextDepth());
}

TEST(DirectExecTest, ErrorHandlersDetachFromTheirOwnEngine)
{
	struct Handler final : C4AulErrorHandler
	{
		int errors = 0;
		void OnError(const char *) override { ++errors; }
		void OnWarning(const char *) override {}
	};
	C4StringTable strings;
	C4AulScriptEngine first;
	auto handler = std::make_unique<Handler>();
	first.RegisterErrorHandler(handler.get());
	C4AulScriptEngine second;
	first.AulExec.DirectExec(nullptr, "1 / 0", "handled");
	EXPECT_EQ(1, handler->errors);
	handler.reset();
	first.AulExec.DirectExec(nullptr, "1 / 0", "default");
	EXPECT_EQ(1, first.errCnt);
	EXPECT_EQ(0, second.errCnt);
	EXPECT_THROW(first.AulExec.DirectExec(nullptr, "1 / 0", "throw", true), C4AulError);
	EXPECT_EQ(&second, &C4AulScriptEngine::Active());
	EXPECT_EQ(C4Value(42), first.AulExec.DirectExec(nullptr, "6 * 7", "recovered"));
}

#ifndef NOAULDEBUG
TEST(DirectExecTest, DebuggerLifetime)
{
	struct TestDebugger final : C4AulExec::Debugger
	{
		int steps = 0;
		void DebugStep(C4AulBCC *, C4Value *) override { ++steps; }
	};
	C4StringTable strings;
	C4AulScriptEngine engine;
	auto &exec = engine.AulExec;
	auto debugger = std::make_unique<TestDebugger>();
	auto *observer = debugger.get();
	exec.debugger = std::move(debugger);
	exec.DirectExec(nullptr, "__debugbreak()", "unit test script");
	EXPECT_EQ(1, observer->steps);
	engine.Clear();
	EXPECT_FALSE(exec.debugger);
}
#endif

template<typename T>
bool operator==(const C4Set<T>& lhs, const C4Set<T>& rhs)
{
	if (lhs.GetSize() != rhs.GetSize()) return false;
	auto lit = lhs.First();
	auto rit = rhs.First();
	while(!!lit) {
		if (!C4Set<T>::Equals(*lit, *rit)) return false;
		lit = lhs.Next(lit);
		rit = rhs.Next(rit);
	}
	return true;
}

#include "script/C4ScriptHost.h"
class TestHost : public C4ScriptHost
{
public:
	void test_equality(const TestHost& rhs) const
	{
		// C4ScriptHost
		EXPECT_EQ(Includes, rhs.Includes);
		EXPECT_EQ(Appends, rhs.Appends);
		EXPECT_EQ(Script, rhs.Script);
		EXPECT_EQ(Resolving, rhs.Resolving);
		EXPECT_EQ(IncludesResolved, rhs.IncludesResolved);
		EXPECT_EQ(LocalValues, rhs.LocalValues);

		// C4AulScript
		EXPECT_EQ(ScriptName, rhs.ScriptName);
	}
	virtual bool Parse() { ADD_FAILURE() << "tried to call Parse()"; return false; }
	virtual void UnLink() { FAIL() << "tried to call UnLink()"; }
	virtual bool Load(C4Group &hGroup, const char *szFilename,
	          const char *szLanguage, C4LangStringTable *pLocalTable)
			  { ADD_FAILURE() << "tried to call Load()"; return false; }


	virtual void Clear() { FAIL() << "tried to call Clear()";}
	virtual void ResetProfilerTimes() { FAIL() << "tried to call ResetProfilerTimes()"; }
	virtual void CollectProfilerTimes(class C4AulProfiler &rProfiler) { FAIL() << "tried to call CollectProfilerTimes()"; }
	virtual bool ReloadScript(const char *szPath, const char *szLanguage){ ADD_FAILURE() << "tried to call ReloadScript()"; return false; }
	virtual bool ResolveIncludes(C4DefList *rDefs){ ADD_FAILURE() << "tried to call ResolveIncludes()"; return false; }
	virtual bool ResolveAppends(C4DefList *rDefs){ ADD_FAILURE() << "tried to call ResolveAppends()"; return false; }
};

TEST(DirectExecTest, HostUnmodifedByParseTest)
{
	C4StringTable Strings;
	C4AulScriptEngine ScriptEngine;
	TestHost host;
	TestHost host2;
	host.test_equality(host2);
	char szScript[] = "8*5";
	C4AulScriptFunc *pFunc = new C4AulScriptFunc(host.GetPropList(), nullptr, nullptr, szScript);
	host.test_equality(host2);
	pFunc->ParseDirectExecStatement(&ScriptEngine);
	host.test_equality(host2);
	delete pFunc;
}
