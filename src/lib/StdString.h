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
// Helpers for std::string and std::string_view

#ifndef INC_STDSTRING_H
#define INC_STDSTRING_H

#include <cstdarg>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// printf-style formatting
std::string FormatString(const char *format, ...) GNUC_FORMAT_ATTRIBUTE;
std::string FormatStringV(const char *format, va_list args);
// Appends printf-style formatted text
void AppendFormat(std::string &text, const char *format, ...) GNUC_FORMAT_ATTRIBUTE_O;

// Comparison
constexpr bool StartsWith(std::string_view text, std::string_view prefix) { return text.starts_with(prefix); }
constexpr bool EndsWith(std::string_view text, std::string_view suffix) { return text.ends_with(suffix); }
// ASCII case-insensitive
bool EqualsNoCase(std::string_view a, std::string_view b);
bool StartsWithNoCase(std::string_view text, std::string_view prefix);

// Replaces every occurrence of old_text that starts at or after start.
// Returns the number of replacements.
int ReplaceAll(std::string &text, std::string_view old_text, std::string_view new_text, size_t start = 0);
// Replaces every old_char. Returns the number of replacements.
int ReplaceChar(std::string &text, char old_char, char new_char);

// The idx-th section of a list like "Section1;Section2;Section3", or nothing
// if there are fewer sections. An existing section may be empty.
std::optional<std::string_view> GetSection(std::string_view list, size_t idx, char separator = ';');
// Removes everything from the first separator on and returns what came after
// it, or returns nothing and leaves text alone if there is no separator.
std::optional<std::string> SplitAtChar(std::string &text, char separator);
// The text up to the first stop character, or all of it
std::string_view TextUntil(std::string_view text, char stop);

// Removes white space at both ends. Returns whether anything was removed.
bool TrimSpaces(std::string &text);
std::string_view TrimSpaces(std::string_view text);
// ASCII only
void ToLowerCase(std::string &text);
void ToUpperCase(std::string &text);
// Whether the first character is one of initial_chars and the rest are mid_chars
bool ValidateChars(std::string_view text, std::string_view initial_chars, std::string_view mid_chars);
// Puts a backslash before backslashes and double quotes
std::string EscapeString(std::string_view text);

// Appends a code point as UTF-8
void AppendCharacter(std::string &text, uint32_t code_point);
// Appends the directory separator unless text already ends with one
void AppendBackslash(std::string &text);
// If text is not valid UTF-8, assumes it is windows-1252 and converts it to
// UTF-8. Returns whether it converted.
bool EnsureUnicode(std::string &text);

// Module lists: lists like "Objects.ocd;Arena.ocd" that the configuration and
// scenarios use. Modules are compared without surrounding spaces, and by
// default without regard to ASCII case.
// The idx-th module, or nothing if there are fewer
std::optional<std::string> GetModule(std::string_view list, size_t idx);
// Index of module in list, or nothing if it isn't in there
std::optional<size_t> FindModule(std::string_view list, std::string_view module, bool case_sensitive = false);
inline bool IsModule(std::string_view list, std::string_view module, bool case_sensitive = false) { return FindModule(list, module, case_sensitive).has_value(); }
// Appends module unless it is empty or already in the list. Returns whether it appended.
bool AddModule(std::string &list, std::string_view module, bool case_sensitive = false);
void AddModules(std::string &list, std::string_view modules, bool case_sensitive = false);
// Removes module. Returns whether it was in the list.
bool RemoveModule(std::string &list, std::string_view module, bool case_sensitive = false);
void RemoveModules(std::string &list, std::string_view modules, bool case_sensitive = false);
// Number of non-empty modules
size_t ModuleCount(std::string_view list);

// Whole files
std::optional<std::string> LoadFileToString(const char *filename);
bool SaveStringToFile(const char *filename, std::string_view text);

#endif // INC_STDSTRING_H
