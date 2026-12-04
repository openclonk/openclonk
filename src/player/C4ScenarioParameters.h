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

/* Structures for object and player info components */

#ifndef INC_C4ScenarioParameters
#define INC_C4ScenarioParameters

// Definition for a custom setting for the scenario
class C4ScenarioParameterDef
{
public:
	// what kind of parameter?
	enum ParameterType
	{
		SPDT_Enum, // only one type so far
	};

	// single option for an enum type parameter
	struct Option
	{
		int32_t Value; // integer value that will be assigned to the script constant
		std::string Name; // localized name
		std::string Description; // localized description. to be displayed as hover text for this option.

		void CompileFunc(StdCompiler *pComp);
	};

private:
	std::string Name; // localized name
	std::string Description; // localized description. to be displayed as hover text for this parameter input control
	std::string ID; // Identifier for value storage and script access
	ParameterType Type{SPDT_Enum}; // Type of parameter. Always enum.

	std::vector<Option> Options; // possible options to be selected for an enum type
	int32_t Default{0}; // value of option selected by default for an enum type
	int32_t LeagueValue{0}; // if nonzero, option is forced to this value in league games

	std::string Achievement; // if this parameter is an achievement, this string contains the name of the achievement graphics to be used

public:
	C4ScenarioParameterDef() = default;
	~C4ScenarioParameterDef() = default;

	const char *GetName() const { return Name.c_str(); }
	const char *GetDescription() const { return Description.empty() ? nullptr : Description.c_str(); } // nullptr if there is none
	const char *GetID() const { return ID.c_str(); }
	ParameterType GetType() const { return Type; }
	int32_t GetDefault() const { return Default; }
	int32_t GetLeagueValue() const { return LeagueValue; }
	const Option *GetOptionByValue(int32_t val) const;
	const Option *GetOptionByIndex(size_t idx) const;

	bool IsAchievement() const { return !Achievement.empty(); }
	const char *GetAchievement() const { return Achievement.c_str(); }

	void CompileFunc(StdCompiler *pComp);
};

// Definitions of custom parameters that can be set before scenario start
class C4ScenarioParameterDefs
{
	std::vector<C4ScenarioParameterDef> Parameters;

public:
	C4ScenarioParameterDefs() = default;
	~C4ScenarioParameterDefs() = default;

	void Clear() { Parameters.clear(); }

	const C4ScenarioParameterDef *GetParameterDefByIndex(size_t idx) const;

	bool Load(C4Group &hGroup, class C4LangStringTable *pLang);
	void CompileFunc(StdCompiler *pComp);

	void RegisterScriptConstants(const class C4ScenarioParameters &values); // register constants for all parameters in script engine
};

// Parameter values that correspond to settings offered in C4ScenarioParameterDefs
class C4ScenarioParameters
{
	std::map<std::string, int32_t> Parameters;

public:
	C4ScenarioParameters() = default;
	~C4ScenarioParameters() = default;

	void Clear();
	void Merge(const C4ScenarioParameters &other);

	int32_t GetValueByID(const char *id, int32_t default_value) const;
	void SetValue(const char *id, int32_t value, bool only_if_larger);

	void CompileFunc(StdCompiler *pComp);

	static std::string AddFilename2ID(const char *filename, const char *id);
};



#endif // INC_C4ScenarioParameters
