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

#include "C4Include.h"
#include "c4group/C4Language.h"
#include "c4group/C4LangStringTable.h"

#include "lib/C4InputValidation.h"

C4LangStringTable C4LangStringTable::system_string_table;

void C4LangStringTable::AppendFallback(const C4LangStringTable &fallback)
{
	if (fallback.Data.empty()) return;
	if (Data.empty())
	{
		Filename = fallback.Filename;
		FilePath = fallback.FilePath;
	}
	if (!Data.empty()) Data += '\n';
	Data += fallback.Data;
	OnLoad();
}

bool C4LangStringTable::Load(C4GroupSet &groups, const char *filename, const char *languages)
{
	Clear();
	for (int i = 0; auto entry = C4Group_GetSegment(filename, i, '|'); ++i)
	{
		if (entry->find("%s") == std::string::npos)
		{
			if (C4ComponentHost::Load(groups, entry->c_str(), "")) return true;
			continue;
		}
		bool loaded = false;
		std::string sequence = languages ? languages : "";
		sequence += ",US";
		std::set<std::string> seen;
		for (int lang = 0; auto code = GetSection(sequence, lang, ','); ++lang)
		{
			while (!code->empty() && IsWhiteSpace(code->front())) code->remove_prefix(1);
			const std::string language(code->substr(0, 2));
			if (language.empty() || !seen.insert(language).second) continue;
			C4LangStringTable part;
			if (!part.C4ComponentHost::Load(groups, entry->c_str(), language.c_str())) continue;
			if (!loaded)
			{
				Data = part.Data;
				Filename = part.Filename;
				FilePath = part.FilePath;
				loaded = true;
			}
			else AppendFallback(part);
		}
		if (loaded) { OnLoad(); return true; }
	}
	return false;
}

bool C4LangStringTable::HasTranslation(const std::string &text) const
{
	if (strings.empty())
		PopulateStringTable();
	return strings.find(text) != strings.end();
}

const std::string &C4LangStringTable::Translate(const std::string &text) const
{
	if (strings.empty())
		PopulateStringTable();
	Table::const_iterator it = strings.find(text);
	if (it == strings.end())
	{
		throw NoSuchTranslation(text);
	}
	return it->second;
}

void C4LangStringTable::PopulateStringTable() const
{
	assert(strings.empty());

	strings.clear();
	std::string key, value;

	// read table
	const char *data = GetData();
	if (!data || !*data)
		return;

	enum { PSTS_Key, PSTS_Val } state = PSTS_Key;
	do
	{
		if (state == PSTS_Key)
		{
			if (*data == '=')
			{
				state = PSTS_Val;
			}
			else if (*data == '\0' || *data == '\n' || *data == '\r')
			{
				if (!key.empty() && key[0]!='#')
					LogF(R"(%s: string table entry without a value: "%s")", GetFilePath() ? GetFilePath() : "<unknown>", key.c_str());
				key.clear();
			}
			else
			{
				key.push_back(*data);
			}
		}
		else
		{
			if (*data == '\0' || *data == '\n' || *data == '\r')
			{
				strings.insert(std::make_pair(key, value));
				key.clear(); value.clear();
				state = PSTS_Key;
			}
			else
			{
				value.push_back(*data);
			}
		}
	}
	while (*data++);
}

std::string C4LangStringTable::ReplaceStrings(std::string_view text) const
{
	std::string result;
	// Part of text that has been copied to result
	size_t copied = 0;
	for (size_t pos = text.find('$'); pos != std::string_view::npos; pos = text.find('$', pos))
	{
		// Get name
		size_t name_start = pos + 1;
		size_t name_length = std::min<size_t>(text.find('$', name_start) - name_start, C4MaxName);
		pos = name_start + name_length + 1;
		if (name_start + name_length >= text.size() || text[name_start + name_length] != '$') continue;
		std::string name(text.substr(name_start, name_length));
		// valid?
		bool valid = true;
		for (char c : name)
			if (!IsIdentifier(c))
				valid = false;
		if (!valid) continue;
		try
		{
			// search in string table
			const std::string &entry = Translate(name);
			result.append(text, copied, name_start - 1 - copied);
			result.append(TextUntil(TextUntil(entry, '\n'), '\r'));
			copied = pos;
		}
		catch (NoSuchTranslation &)
		{
			LogF(R"(%s: string table entry not found: "%s")", GetFilePath() ? GetFilePath() : "<unknown>", name.c_str());
		}
	}
	result.append(text, copied);
	return result;
}

