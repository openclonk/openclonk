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

/* All kinds of valuable helpers */

#ifndef INC_STANDARD
#define INC_STANDARD

#include <type_traits>

// The Clear/Default functions that exist on most OpenClonk classes are A
// BAD IDEA because the caller has no guarantee that every member has been
// properly cleared/initialized. The proper way to handle this, which is
// using ctors/dtors, is hard to integrate into the current design. To help
// with this, InplaceReconstruct will destroy and default-construct an object
// in the same memory. The nothrow test attempts to ensure that the object
// will not end up in a destroyed state when the ctor fails (by checking that
// the ctor cannot fail beforehand).
template<class T>
std::enable_if_t<std::is_nothrow_default_constructible_v<T>>
inline InplaceReconstruct(T *obj)
{
	obj->~T();
	new (obj) T();
}

// Small helpers
template <class T> constexpr T Abs(T val) { return val > 0 ? val : -val; }
template <class T, class U, class V> constexpr bool Inside(T ival, U lbound, V rbound) { return ival >= lbound && ival <= rbound; }
template <class T> constexpr T Clamp(T bval, T lbound, T rbound) { return bval < lbound ? lbound : bval > rbound ? rbound : bval; }
template <class T> constexpr int Sign(T val) { return val < 0 ? -1 : val > 0 ? 1 : 0; }

constexpr int DWordAligned(int val)
{
	if (val%4) { val>>=2; val<<=2; val+=4; }
	return val;
}

int32_t Distance(int32_t iX1, int32_t iY1, int32_t iX2, int32_t iY2);
int32_t Angle(int32_t iX1, int32_t iY1, int32_t iX2, int32_t iY2, int32_t iPrec = 1);
int Pow(int base, int exponent);

// 32 bit integer arithmetic that wraps around on overflow, as script integers
// do. Plain signed overflow is undefined behaviour, and compilers may then
// produce different results, which desyncs games across platforms.
constexpr int32_t WrappingAdd(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
constexpr int32_t WrappingSub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
constexpr int32_t WrappingMul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
constexpr int32_t WrappingNeg(int32_t a) { return static_cast<int32_t>(0u - static_cast<uint32_t>(a)); }
// Shift counts are taken modulo 32, as x86 and ARM hardware do
constexpr int32_t WrappingShl(int32_t a, int32_t n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << (n & 31)); }
constexpr int32_t WrappingShr(int32_t a, int32_t n) { return a >> (n & 31); }
int32_t StrToI32(const char *s, int base, const char **scan_end);

template <class T>
std::enable_if_t<std::is_trivially_copyable_v<T>>
inline ZeroMem(T *lpMem, size_t dwSize)
{
	std::memset(lpMem,'\0',dwSize);
}

inline void MemCopy(const void *lpMem1, void *lpMem2, size_t dwSize)
{
	std::memmove(lpMem2,lpMem1,dwSize);
}

bool IsIdentifier(char cChar);
inline char CharCapital(char cChar) { return std::toupper(cChar); }
inline bool IsWhiteSpace(char cChar) { return !!std::isspace((unsigned char)cChar); }

// Read-only helpers for C strings. They treat a null pointer like an empty
// string (SEqual and friends: as unequal to everything). Text that the engine
// keeps is std::string; see lib/StdString.h for its helpers.
inline size_t SLen(const char *sptr) { return sptr?std::strlen(sptr):0; }

// get a character at the current string pos and advance pos by that character
uint32_t GetNextUTF8Character(const char **pszString); // GetNextCharacter helper
inline uint32_t GetNextCharacter(const char **pszString)
{
	unsigned char c=**pszString;
	if (c<128) { ++*pszString; return c; }
	else return GetNextUTF8Character(pszString);
}
// Get string length in characters (not bytes)
int GetCharacterCount(const char * s);

inline bool SEqual(const char *szStr1, const char *szStr2) { return szStr1&&szStr2?!std::strcmp(szStr1,szStr2):false; }
bool SEqual2(const char *szStr1, const char *szStr2);
bool SEqualNoCase(const char *szStr1, const char *szStr2, int iLen=-1);
bool SEqual2NoCase(const char *szStr1, const char *szStr2, int iLen = -1);

int  SCharPos(char cTarget, const char *szInStr, int iIndex=0);
unsigned int  SCharCount(char cTarget, const char *szInStr, const char *cpUntil=nullptr);

const char *SSearch(const char *szString, const char *szIndex);
const char *SSearchNoCase(const char *szString, const char *szIndex);

const char *SAdvanceSpace(const char *szSPos);
const char *SAdvancePast(const char *szSPos, char cPast);

int SGetLine(const char *szText, const char *cpPosition);
int SLineGetCharacters(const char *szText, const char *cpPosition);

// case sensitive wildcard match with some extra functionality
// can match strings like  "*Cl?nk*vour" to "Clonk Endeavour"
bool SWildcardMatchEx(const char *szString, const char *szWildcard);

#ifdef _WIN32
#define vsnprintf _vsprintf_p
#endif

// Checks a string for conformance with UTF-8
bool IsValidUtf8(const char *string, int length = -1);

std::string vstrprintf(const char *format, va_list args);
std::string strprintf(const char *format, ...) GNUC_FORMAT_ATTRIBUTE;

#endif // INC_STANDARD
