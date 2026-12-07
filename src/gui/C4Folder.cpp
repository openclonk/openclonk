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

/* Core component of a folder */

#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "lib/StdCompiler.h"
#include "gui/C4Folder.h"

#include "c4group/C4Group.h"
#include "c4group/C4Components.h"


//================= C4FolderHead ====================

void C4FolderHead::Default()
{
	Index = 0;
}

void C4FolderHead::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkNamingAdapt(Index,                     "Index",                0));
}

//=================== C4Folder ======================

C4Folder::C4Folder()
{
	Default();
}

void C4Folder::Default()
{
	Head.Default();
}

bool C4Folder::Load(C4Group &hGroup)
{
	// Load
	std::optional<std::string> Source = hGroup.LoadEntryString(C4CFN_FolderCore, true);
	if (!Source) return false;
	// Compile
	if (!Compile(Source->c_str())) return false;
	// Success
	return true;
}

void C4Folder::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkNamingAdapt(Head, "Head"));
}

bool C4Folder::Compile(const char *szSource)
{
	Default();
	return CompileFromBuf_LogWarn<StdCompilerINIRead>(*this, szSource ? szSource : "", C4CFN_FolderCore);
}

