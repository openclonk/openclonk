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
// Loads StringTbl* and replaces $..$-strings by localized versions

#ifndef INC_C4LangStringTable
#define INC_C4LangStringTable

#include "c4group/C4ComponentHost.h"

class C4LangStringTable : public C4ComponentHost
{
	// Contains the localization string->string mapping. Populated lazily from PopulateStringTable, thus mutable.
	typedef std::map<std::string, std::string> Table;
	mutable Table strings;
	void PopulateStringTable() const;
	int32_t ref_count{1}; // ref counter initialized to 1 on ctor; delete when zero is reached
public:
	C4LangStringTable() = default;
	using C4ComponentHost::Load;
	bool Load(C4GroupSet &groups, const char *filename, const char *languages = nullptr) override;
	const std::string &Translate(const std::string &text) const;
	bool HasTranslation(const std::string &text) const;
	// Replaces $Name$ by the translation of Name
	std::string ReplaceStrings(std::string_view text) const;
	void ReplaceStrings(std::string &text) const { text = ReplaceStrings(std::string_view(text)); }

	void AddRef() { ++ref_count;  }
	void DelRef() { if (!--ref_count) delete this; }

	class NoSuchTranslation : public std::runtime_error
	{
	public:
		NoSuchTranslation(const std::string &text) : std::runtime_error(R"(No such translation: ")" + text + R"(")") {}
	};

	static inline C4LangStringTable &GetSystemStringTable() { return system_string_table; }
protected:
	void OnLoad() override { strings.clear(); } // Make sure we re-populate when the string table is reloaded

private:
	void AppendFallback(const C4LangStringTable &fallback);
	static C4LangStringTable system_string_table;
};

#endif // INC_C4LangStringTable
