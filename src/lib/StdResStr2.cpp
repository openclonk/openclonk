/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

/* Load strings from a primitive memory string table */

#include "C4Include.h"
#include "c4group/C4Language.h"

const int ResStrMaxLen = 4096;
const char *LoadResStrNoAmp(const char *id)
{
	// The returned pointer stays valid until the next call. Keep the capacity,
	// so it only moves for strings longer than ResStrMaxLen.
	static std::string strResult;
	if (strResult.capacity() < ResStrMaxLen) strResult.reserve(ResStrMaxLen);
	strResult.clear();
	const char * str = LoadResStr(id);
	for (const char * cps = str; *cps; ++cps)
	{
		if (*cps != '&')
			strResult += *cps;
	}
	return strResult.c_str();
}
