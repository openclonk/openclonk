/*
* OpenClonk, http://www.openclonk.org
*
* Copyright (c) 2016, The OpenClonk Team and contributors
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

// Testing behaviour of some predefined C4Script functions.

#include "C4Include.h"
#include "AulTest.h"
#include "TestLog.h"

#include "script/C4Aul.h"

class AulPredefFunctionTest : public AulTest
{};

using ::testing::StartsWith;
using ::testing::AnyNumber;
using ::testing::_;

TEST_F(AulPredefFunctionTest, Translate)
{
	// Expect the engine to warn when it can't find a translation
	::testing::NiceMock<LogMock> log;
	EXPECT_CALL(log, DebugLogF(testing::StrEq(R"(WARNING: Translate: no translation for string "%s")"), _));
	EXPECT_CALL(log, DebugLog(StartsWith(" by: "))).Times(AnyNumber()); // ignore stack trace

	EXPECT_EQ(C4VString("a"), RunExpr("Translate(\"a\")"));
}

TEST_F(AulPredefFunctionTest, Min_int_int)
{
	// Test that Min(int, int) returns the smaller of two values.
	EXPECT_EQ(C4VInt(0), RunExpr("Min(0, 1)"));
	EXPECT_EQ(C4VInt(0), RunExpr("Min(1, 0)"));
	
	EXPECT_EQ(C4VInt(-1), RunExpr("Min(-1, 0)"));
	EXPECT_EQ(C4VInt(-1), RunExpr("Min(0, -1)"));

	EXPECT_EQ(C4VINT_MIN, RunExpr("Min(-2147483648, 0)"));
	EXPECT_EQ(C4VINT_MIN, RunExpr("Min(0, -2147483648)"));

	EXPECT_EQ(C4VInt(0), RunExpr("Min(2147483647, 0)"));
	EXPECT_EQ(C4VInt(0), RunExpr("Min(0, 2147483647)"));
}

TEST_F(AulPredefFunctionTest, Min_array)
{
	// Test that Min(array<int>) returns the smallest array item.
	EXPECT_EQ(C4VNull, RunExpr("Min([])"));

	EXPECT_EQ(C4VInt(0), RunExpr("Min([0, 1, 2])"));
	EXPECT_EQ(C4VInt(0), RunExpr("Min([2, 1, 0])"));

	EXPECT_EQ(C4VInt(-1), RunExpr("Min([-1, 0, 1])"));
	EXPECT_EQ(C4VInt(-1), RunExpr("Min([1, 0, -1])"));

	EXPECT_EQ(C4VINT_MIN, RunExpr("Min([-2147483648, 0, 2147483647])"));
	EXPECT_EQ(C4VINT_MIN, RunExpr("Min([2147483647, 0, -2147483648])"));
}

TEST_F(AulPredefFunctionTest, Min_Invalid)
{
	// Test that Min(array) fails if any item is not (convertible to) int.
	EXPECT_THROW(RunExpr("Min([[]])"), C4AulExecError);
	EXPECT_THROW(RunExpr("Min([0, []])"), C4AulExecError);
	EXPECT_THROW(RunExpr("Min([0, 1, {}])"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Min([0, ""]))"), C4AulExecError);

	// Test that Min(a, b) fails if a or b are not (convertible to) int.
	EXPECT_THROW(RunExpr("Min({}, 1)"), C4AulExecError);
	EXPECT_THROW(RunExpr("Min(0, {})"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Min("", 1))"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Min(0, ""))"), C4AulExecError);
}

TEST_F(AulPredefFunctionTest, Max_int_int)
{
	// Test that Max(int, int) returns the larger of two values.
	EXPECT_EQ(C4VInt(1), RunExpr("Max(0, 1)"));
	EXPECT_EQ(C4VInt(1), RunExpr("Max(1, 0)"));

	EXPECT_EQ(C4VInt(0), RunExpr("Max(-1, 0)"));
	EXPECT_EQ(C4VInt(0), RunExpr("Max(0, -1)"));

	EXPECT_EQ(C4VInt(0), RunExpr("Max(-2147483648, 0)"));
	EXPECT_EQ(C4VInt(0), RunExpr("Max(0, -2147483648)"));

	EXPECT_EQ(C4VINT_MAX, RunExpr("Max(2147483647, 0)"));
	EXPECT_EQ(C4VINT_MAX, RunExpr("Max(0, 2147483647)"));
}

TEST_F(AulPredefFunctionTest, Max_array)
{
	// Test that Max(array<int>) returns the largest array item.
	EXPECT_EQ(C4VNull, RunExpr("Max([])"));

	EXPECT_EQ(C4VInt(2), RunExpr("Max([0, 1, 2])"));
	EXPECT_EQ(C4VInt(2), RunExpr("Max([2, 1, 0])"));

	EXPECT_EQ(C4VInt(1), RunExpr("Max([-1, 0, 1])"));
	EXPECT_EQ(C4VInt(1), RunExpr("Max([1, 0, -1])"));

	EXPECT_EQ(C4VINT_MAX, RunExpr("Max([-2147483648, 0, 2147483647])"));
	EXPECT_EQ(C4VINT_MAX, RunExpr("Max([2147483647, 0, -2147483648])"));
}

TEST_F(AulPredefFunctionTest, Max_Invalid)
{
	// Test that Max(array) fails if any item is not (convertible to) int.
	EXPECT_THROW(RunExpr("Max([[]])"), C4AulExecError);
	EXPECT_THROW(RunExpr("Max([0, []])"), C4AulExecError);
	EXPECT_THROW(RunExpr("Max([0, 1, {}])"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Max([0, ""]))"), C4AulExecError);

	// Test that Max(a, b) fails if a or b are not (convertible to) int.
	EXPECT_THROW(RunExpr("Max({}, 1)"), C4AulExecError);
	EXPECT_THROW(RunExpr("Max(0, {})"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Max("", 1))"), C4AulExecError);
	EXPECT_THROW(RunExpr(R"(Max(0, ""))"), C4AulExecError);
}

TEST_F(AulPredefFunctionTest, Abs)
{
	EXPECT_EQ(C4VInt(0), RunExpr("Abs()"));
	EXPECT_EQ(C4VInt(1), RunExpr("Abs(-1)"));
	EXPECT_EQ(C4VInt(1), RunExpr("Abs(1)"));
	EXPECT_EQ(C4VINT_MIN, RunExpr("Abs(-2147483648)"));
	EXPECT_EQ(C4VINT_MIN, RunExpr("Abs(2147483648)"));
	EXPECT_EQ(C4VINT_MAX, RunExpr("Abs(-2147483647)"));
	EXPECT_EQ(C4VINT_MAX, RunExpr("Abs(2147483647)"));
}

TEST_F(AulPredefFunctionTest, CreateEffect)
{
	EXPECT_EQ(C4VInt(3), RunScript("local A = { Start=func() { this.Magicnumber = 3; } }; func Main() { return CreateEffect(A, 1).Magicnumber; }"));
	EXPECT_EQ(C4VInt(3), RunScript("local A = { Construction=func() { this.Magicnumber = 3; } }; func Main() { return CreateEffect(A, 1).Magicnumber; }"));
}

TEST_F(AulPredefFunctionTest, ParseInt)
{
	auto ParseInt = [this](const std::string &value) { return RunExpr("ParseInt(\"" + value + "\")"); };
	EXPECT_EQ(C4VInt(0), ParseInt("0"));
	EXPECT_EQ(C4VInt(0), ParseInt("-0"));
	EXPECT_EQ(C4VInt(0), ParseInt("+0"));
	EXPECT_EQ(C4VINT_MIN, ParseInt("-2147483648"));
	EXPECT_EQ(C4VINT_MAX, ParseInt("2147483647"));

	EXPECT_EQ(C4VNull, ParseInt(""));
	EXPECT_EQ(C4VNull, ParseInt("-"));
	EXPECT_EQ(C4VNull, ParseInt("+"));
	EXPECT_EQ(C4VNull, ParseInt("--23"));
	EXPECT_EQ(C4VNull, ParseInt("-+1234"));
	EXPECT_EQ(C4VNull, ParseInt("a"));
	EXPECT_EQ(C4VNull, ParseInt("0a"));
	EXPECT_EQ(C4VNull, ParseInt("2147483647a"));
}

TEST_F(AulPredefFunctionTest, Trivial)
{
	EXPECT_EQ(C4VInt(100), RunExpr("Sin(900,100,10)"));
	EXPECT_EQ(C4VInt(0), RunExpr("Cos(900,100,10)"));
	EXPECT_EQ(C4VInt(4), RunExpr("Sqrt(16)"));
	EXPECT_EQ(C4VInt(141), RunExpr("Distance(0,0,100,100)"));
	EXPECT_EQ(C4VInt(13500), RunExpr("Angle(0,0,100,100,100)"));
	EXPECT_EQ(C4VInt(90), RunExpr("ArcSin(1,1)"));
	EXPECT_EQ(C4VInt(0), RunExpr("ArcCos(1,1)"));
	EXPECT_EQ(C4VInt(2), RunExpr("BoundBy(1,2,3)"));
	EXPECT_EQ(C4Value(false), RunExpr("Inside(1,2,3)"));
	EXPECT_EQ(C4VArray(new C4ValueArray), RunExpr("CreateArray()"));
	EXPECT_EQ(C4VPropList(C4PropList::New(0)), RunExpr("CreatePropList()"));
	EXPECT_EQ(C4VInt(42), RunExpr("GetProperty(\"a\",{a=42})"));
	EXPECT_EQ(C4VInt(42), RunCode("var p = {}; SetProperty(\"a\",42,p); return p.a;"));
	EXPECT_EQ(C4Value(), RunCode("var p = {a=42}; ResetProperty(\"a\",p); return p.a;"));
	EXPECT_EQ(C4VInt('a'), RunExpr("GetChar(\"a\")"));
	EXPECT_EQ(C4VInt(C4V_Int), RunExpr("GetType(42)"));
	EXPECT_EQ(C4VInt(0), RunExpr("ModulateColor()"));
	EXPECT_EQ(C4VInt(1), RunExpr("WildcardMatch(\"a\",\"*\")"));
	EXPECT_EQ(C4VInt(1), RunExpr("GetLength([0])"));
	EXPECT_EQ(C4VNull, RunCode("var a=[0]; SetLength(a,0); return a[0];"));
	EXPECT_EQ(C4VInt(-1), RunExpr("GetIndexOf([42],{})"));
	EXPECT_EQ(C4VInt(0), RunExpr("GetIndexOf([42],42)"));
	EXPECT_EQ(C4Value(true), RunExpr("DeepEqual({a=[42]},{a=[42]})"));
	EXPECT_EQ(C4Value(false), RunExpr("DeepEqual([1,2,3],[3,2,1])"));
	EXPECT_EQ(C4Value(true), RunCode("var a = [3,2,1]; SortArray(a); return DeepEqual([1,2,3], a);"));
	EXPECT_EQ(C4Value(true), RunCode("var a = [{a=2},{a=1}]; SortArrayByProperty(a,\"a\"); return DeepEqual([{a=1},{a=2}], a);"));
	EXPECT_EQ(C4Value(true), RunCode("var a = [[1,2],[3,1]]; SortArrayByArrayElement(a,1); return DeepEqual([[3,1],[1,2]], a);"));
	EXPECT_EQ(C4Value(true), RunExpr("DeepEqual([\"a\",\"b\"], GetProperties({a=1,b=2}))"));
}

TEST_F(AulPredefFunctionTest, NilPropertyShadowsPrototypeUntilReset)
{
	EXPECT_EQ(C4VNull, RunCode("var p = {Prototype={a=42}, a=1}; p.a=nil; return p.a;"));
	EXPECT_EQ(C4VInt(42), RunCode("var p = {Prototype={a=42}, a=nil}; ResetProperty(\"a\",p); return p.a;"));
}

TEST_F(AulPredefFunctionTest, StringOrderAndReplace)
{
	// SortArray sorts strings by length first, then by content
	EXPECT_EQ(C4Value(true), RunCode("var a = [\"ab\", \"b\", \"aa\", \"c\"]; SortArray(a); return DeepEqual([\"b\", \"c\", \"aa\", \"ab\"], a);"));
	// ReplaceString keeps its historical matching
	EXPECT_EQ(C4VString("xyc"), RunExpr("ReplaceString(\"abc\", \"ab\", \"xy\")"));
	EXPECT_EQ(C4VString("a-b-"), RunExpr("ReplaceString(\"a+b+\", \"+\", \"-\")"));
	EXPECT_EQ(C4VString("aab"), RunExpr("ReplaceString(\"aab\", \"ab\", \"x\")"));
	EXPECT_EQ(C4VString("a-b-"), RunExpr("ReplaceString(\"ab\", \"\", \"-\")"));
	EXPECT_EQ(C4VString("{a = 1, b = \"x\"}"), RunExpr("Format(\"%v\", {a=1, b=\"x\"})"));
}

TEST_F(AulPredefFunctionTest, ComputeHash)
{
	// Scenarios store hashes (e.g. keypad codes), so the output must never change.
	// The raw BLAKE2b-160 digest of "abc" is 384264f676f39536840523f284921cdc68b6846b.
	EXPECT_EQ(C4VString("i6}fHCjQ$SGASQ>GPWtgxTSOf"), RunExpr("_Crypto->_ComputeHash(\"abc\", 25)"));
}

TEST_F(AulPredefFunctionTest, ConstrainRopeLength)
{
	// Links longer than allowed are shortened according to the masses, others are left alone
	EXPECT_EQ(C4Value(true), RunCode(
		"var r = [{x=0,y=0,mass=0}, {x=1000,y=0,mass=1}, {x=1100,y=0,mass=true}];"
		"ConstrainRopeLength(r, 500, 700);"
		"return DeepEqual(r, [{x=0,y=0,mass=0}, {x=500,y=0,mass=1}, {x=1100,y=0,mass=true}]);"));
	EXPECT_EQ(C4Value(true), RunCode(
		"var r = [{x=0,y=0,mass=1}, {x=0,y=1000,mass=1}];"
		"ConstrainRopeLength(r, 0, 500);"
		"return r[0].y == 250 && r[1].y == 750;"));

	// Must match the script calculation bit by bit, including overflows for very long links
	EXPECT_EQ(C4Value(true), RunScript(R"(
static seed;
func Rnd(int range) { seed = seed * 1103515245 + 12345; return ((seed >> 16) & 32767) * range / 32768 - range / 2; }
func Reference(array r, int segment_length, int last_length)
{
	for (var i = 0; i < GetLength(r) - 1; i++)
	{
		var restlength = segment_length;
		if (i == GetLength(r) - 2) restlength = last_length;
		var delta1 = r[i + 1].x - r[i].x;
		var delta2 = r[i + 1].y - r[i].y;
		var delta_length = Sqrt(delta1**2 + delta2**2);
		if (delta_length < restlength) continue;
		var invmass1 = r[i].mass;
		var invmass2 = r[i + 1].mass;
		delta1 = delta1 * (delta_length - restlength) / (delta_length * (invmass1 + invmass2));
		delta2 = delta2 * (delta_length - restlength) / (delta_length * (invmass1 + invmass2));
		r[i].x += delta1 * invmass1;
		r[i].y += delta2 * invmass1;
		r[i + 1].x -= delta1 * invmass2;
		r[i + 1].y -= delta2 * invmass2;
	}
}
func Main()
{
	seed = 1;
	for (var range in [1500, 4000, 32000])
		for (var run = 0; run < 100; run++)
		{
			var a = [], b = [], x = 0, y = 0;
			for (var i = 0; i < 2 + run % 20; i++)
			{
				x += Rnd(range) * (1 + 3 * (range == 32000));
				y += Rnd(range) * (1 + 3 * (range == 32000));
				var mass = 1 + run % 3;
				if (!i) mass = 0;
				a[i] = {x = x, y = y, mass = mass};
				b[i] = {x = x, y = y, mass = mass};
			}
			for (var pass = 0; pass < 10; pass++)
			{
				Reference(a, 500, 250 + run * 5);
				ConstrainRopeLength(b, 500, 250 + run * 5);
			}
			if (!DeepEqual(a, b)) return false;
		}
	return true;
}
)"));

	EXPECT_THROW(RunExpr("ConstrainRopeLength(nil, 500, 500)"), C4AulExecError);
	EXPECT_THROW(RunExpr("ConstrainRopeLength([{x=0}, nil], 500, 500)"), C4AulExecError);
	EXPECT_THROW(RunExpr("ConstrainRopeLength([{x=0}, {x=1000}], 500, 500)"), C4AulExecError);
}
