/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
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
#include "C4Include.h"
#include "lib/StdString.h"

#ifdef _WIN32
#include "platform/C4windowswrapper.h"
#else
#define O_BINARY 0
#define O_SEQUENTIAL 0
#endif
#include <sys/stat.h>

std::string FormatString(const char *format, ...)
{
	va_list args; va_start(args, format);
	std::string result = FormatStringV(format, args);
	va_end(args);
	return result;
}

std::string FormatStringV(const char *format, va_list args)
{
	va_list args_copy;
	va_copy(args_copy, args);
	int length = vsnprintf(nullptr, 0, format, args_copy);
	va_end(args_copy);
	if (length <= 0) return std::string();
	std::string result(length, '\0');
	vsnprintf(result.data(), length + 1, format, args);
	return result;
}

void AppendFormat(std::string &text, const char *format, ...)
{
	va_list args; va_start(args, format);
	text += FormatStringV(format, args);
	va_end(args);
}

static char LowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }
static char UpperAscii(char c) { return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c; }

bool StartsWith(std::string_view text, std::string_view prefix)
{
	return text.substr(0, prefix.size()) == prefix;
}

bool EndsWith(std::string_view text, std::string_view suffix)
{
	return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool EqualsNoCase(std::string_view a, std::string_view b)
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (LowerAscii(a[i]) != LowerAscii(b[i])) return false;
	return true;
}

bool StartsWithNoCase(std::string_view text, std::string_view prefix)
{
	return text.size() >= prefix.size() && EqualsNoCase(text.substr(0, prefix.size()), prefix);
}

int ReplaceAll(std::string &text, std::string_view old_text, std::string_view new_text, size_t start)
{
	if (old_text.empty()) return 0;
	int count = 0;
	size_t pos = start;
	while ((pos = text.find(old_text, pos)) != std::string::npos)
	{
		text.replace(pos, old_text.size(), new_text);
		pos += new_text.size();
		++count;
	}
	return count;
}

int ReplaceChar(std::string &text, char old_char, char new_char)
{
	int count = 0;
	for (char &c : text)
		if (c == old_char) { c = new_char; ++count; }
	return count;
}

std::optional<std::string_view> GetSection(std::string_view list, size_t idx, char separator)
{
	size_t start = 0;
	for (; idx; --idx)
	{
		size_t end = list.find(separator, start);
		if (end == std::string_view::npos) return std::nullopt;
		start = end + 1;
	}
	return TextUntil(list.substr(start), separator);
}

std::optional<std::string> SplitAtChar(std::string &text, char separator)
{
	size_t pos = text.find(separator);
	if (pos == std::string::npos) return std::nullopt;
	std::string tail = text.substr(pos + 1);
	text.resize(pos);
	return tail;
}

std::string_view TextUntil(std::string_view text, char stop)
{
	return text.substr(0, text.find(stop));
}

static bool IsSpace(char c) { return std::isspace(static_cast<unsigned char>(c)); }

std::string_view TrimSpaces(std::string_view text)
{
	while (!text.empty() && IsSpace(text.front())) text.remove_prefix(1);
	while (!text.empty() && IsSpace(text.back())) text.remove_suffix(1);
	return text;
}

bool TrimSpaces(std::string &text)
{
	std::string_view trimmed = TrimSpaces(std::string_view(text));
	if (trimmed.size() == text.size()) return false;
	text = std::string(trimmed);
	return true;
}

void ToLowerCase(std::string &text)
{
	for (char &c : text) c = LowerAscii(c);
}

void ToUpperCase(std::string &text)
{
	for (char &c : text) c = UpperAscii(c);
}

bool ValidateChars(std::string_view text, std::string_view initial_chars, std::string_view mid_chars)
{
	for (size_t i = 0; i < text.size(); ++i)
		if ((i ? mid_chars : initial_chars).find(text[i]) == std::string_view::npos)
			return false;
	return true;
}

std::string EscapeString(std::string_view text)
{
	std::string result;
	result.reserve(text.size());
	for (char c : text)
	{
		if (c == '\\' || c == '"') result += '\\';
		result += c;
	}
	return result;
}

void AppendCharacter(std::string &text, uint32_t code_point)
{
	if (code_point < 0x80)
		text += static_cast<char>(code_point);
	else if (code_point < 0x800)
	{
		text += static_cast<char>(0xC0 | (code_point >> 6));
		text += static_cast<char>(0x80 | (code_point & 0x3F));
	}
	else if (code_point < 0x10000)
	{
		text += static_cast<char>(0xE0 | (code_point >> 12));
		text += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
		text += static_cast<char>(0x80 | (code_point & 0x3F));
	}
	else if (code_point < 0x110000)
	{
		text += static_cast<char>(0xF0 | (code_point >> 18));
		text += static_cast<char>(0x80 | ((code_point >> 12) & 0x3F));
		text += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
		text += static_cast<char>(0x80 | (code_point & 0x3F));
	}
	// otherwise not a code point; ignore it
}

void AppendBackslash(std::string &text)
{
	if (!text.empty() && text.back() == DirectorySeparator) return;
	text += DirectorySeparator;
}

bool EnsureUnicode(std::string &text)
{
	if (IsValidUtf8(text.c_str(), text.size())) return false;
	// Assume windows-1252 and convert to UTF-8
	static const char *const extra_chars[] =
	{
		// "€", 0, "‚", "ƒ", "„", "…", "†", "‡", "ˆ", "‰", "Š", "‹", "Œ", 0, "Ž", 0,
		// 0, "‘", "’", "“", "”", "•", "–", "—", "˜", "™", "š", "›", "œ", 0, "ž", "Ÿ"
		"\xe2\x82\xac", nullptr, "\xe2\x80\x9a", "\xc6\x92", "\xe2\x80\x9e", "\xe2\x80\xa6", "\xe2\x80\xa0", "\xe2\x80\xa1", "\xcb\x86", "\xe2\x80\xb0", "\xc5\xa0", "\xe2\x80\xb9", "\xc5\x92", nullptr, "\xc5\xbd", nullptr,
		nullptr, "\xe2\x80\x98", "\xe2\x80\x99", "\xe2\x80\x9c", "\xe2\x80\x9d", "\xe2\x80\xa2", "\xe2\x80\x93", "\xe2\x80\x94", "\xcb\x9c", "\xe2\x84\xa2", "\xc5\xa1", "\xe2\x80\xba", "\xc5\x93", nullptr, "\xc5\xbe", "\xc5\xb8"
	};
	std::string result;
	result.reserve(text.size() + 20);
	for (char ch : text)
	{
		unsigned char c = ch;
		if (c < 0x80)
			result += ch;
		// One of the control characters only in ISO/IEC 8859-1, or in the common subset with windows-1252
		else if (c == 0x81 || c == 0x8D || c == 0x8F || c == 0x90 || c == 0x9D || c >= 0xA0)
		{
			result += static_cast<char>(0xC0 | (c >> 6));
			result += static_cast<char>(0x80 | (c & 0x3F));
		}
		else
			result += extra_chars[c - 0x80];
	}
	text = std::move(result);
	return true;
}

std::optional<std::string> GetModule(std::string_view list, size_t idx)
{
	std::optional<std::string_view> section = GetSection(list, idx, ';');
	if (!section) return std::nullopt;
	std::string_view module = *section;
	while (!module.empty() && module.front() == ' ') module.remove_prefix(1);
	while (!module.empty() && module.back() == ' ') module.remove_suffix(1);
	return std::string(module);
}

std::optional<size_t> FindModule(std::string_view list, std::string_view module, bool case_sensitive)
{
	for (size_t i = 0; std::optional<std::string> candidate = GetModule(list, i); ++i)
		if (case_sensitive ? *candidate == module : EqualsNoCase(*candidate, module))
			return i;
	return std::nullopt;
}

bool AddModule(std::string &list, std::string_view module, bool case_sensitive)
{
	if (module.empty() || IsModule(list, module, case_sensitive)) return false;
	if (!list.empty()) list += ';';
	list += module;
	return true;
}

void AddModules(std::string &list, std::string_view modules, bool case_sensitive)
{
	for (size_t i = 0; std::optional<std::string> module = GetModule(modules, i); ++i)
		AddModule(list, *module, case_sensitive);
}

bool RemoveModule(std::string &list, std::string_view module, bool case_sensitive)
{
	std::optional<size_t> idx = FindModule(list, module, case_sensitive);
	if (!idx) return false;
	// Start of the module: after the separator in front of it
	size_t start = 0;
	for (size_t i = 0; i < *idx; ++i) start = list.find(';', start) + 1;
	// Remove it with the separator behind it, or for the last module, with the
	// one in front of it. (SRemoveModule read past the end of the string for
	// the last module.)
	size_t end = list.find(';', start);
	if (end != std::string::npos)
		list.erase(start, end - start + 1);
	else
		list.erase(start > 0 ? start - 1 : 0);
	return true;
}

void RemoveModules(std::string &list, std::string_view modules, bool case_sensitive)
{
	for (size_t i = 0; std::optional<std::string> module = GetModule(modules, i); ++i)
		RemoveModule(list, *module, case_sensitive);
}

size_t ModuleCount(std::string_view list)
{
	size_t count = 0;
	bool new_module = true;
	for (char c : list)
	{
		if (c == ';') new_module = true;
		else if (c != ' ')
		{
			if (new_module) ++count;
			new_module = false;
		}
	}
	return count;
}

std::optional<std::string> LoadFileToString(const char *filename)
{
#ifdef _WIN32
	int fh = _wopen(::GetWideChar(filename), O_BINARY | O_RDONLY | O_SEQUENTIAL, S_IREAD | S_IWRITE);
#else
	int fh = open(filename, O_BINARY | O_CLOEXEC | O_RDONLY | O_SEQUENTIAL, S_IREAD | S_IWRITE);
#endif
	if (fh < 0) return std::nullopt;
	std::string text(FileSize(fh), '\0');
	bool ok = read(fh, text.data(), text.size()) == static_cast<ssize_t>(text.size());
	close(fh);
	if (!ok) return std::nullopt;
	return text;
}

bool SaveStringToFile(const char *filename, std::string_view text)
{
#ifdef _WIN32
	int fh = _wopen(::GetWideChar(filename), O_BINARY | O_CREAT | O_WRONLY | O_SEQUENTIAL | O_TRUNC, S_IREAD | S_IWRITE);
#else
	int fh = open(filename, O_BINARY | O_CLOEXEC | O_CREAT | O_WRONLY | O_SEQUENTIAL | O_TRUNC, S_IREAD | S_IWRITE);
#endif
	if (fh < 0) return false;
	bool ok = write(fh, text.data(), text.size()) == static_cast<ssize_t>(text.size());
	close(fh);
	return ok;
}
