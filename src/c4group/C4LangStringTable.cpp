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
#include "c4group/C4LangStringTable.h"

#include "lib/C4InputValidation.h"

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

void C4LangStringTable::ReplaceStrings(std::string_view source, StdStrBuf &rTarget)
{
	if (source.empty())
	{
		return;
	}
	rTarget.Copy(ReplaceStrings(source).c_str());
}

void C4LangStringTable::ReplaceStrings(StdStrBuf &rBuf)
{
	ReplaceStrings(std::string_view(rBuf), rBuf);
}
