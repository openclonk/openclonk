/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2011-2016, The OpenClonk Team and contributors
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
// markup tags for fonts

#include "C4Include.h"
#include "lib/C4Markup.h"
#include "graphics/C4BltTransform.h"

using namespace std::string_literals;

std::string C4MarkupTag::OpeningTag() const
{
	return "<"s + TagName() + ">";
}

std::string C4MarkupTag::ClosingTag() const
{
	return "</"s + TagName() + ">";
}

void C4MarkupTagItalic::Apply(C4BltTransform &rBltTrf, bool fDoClr, uint32_t &dwClr)
{
	// do sheering
	rBltTrf.mat[1]-=0.3f;
}

void C4MarkupTagColor::Apply(C4BltTransform &rBltTrf, bool fDoClr, uint32_t &dwClr)
{
	// set color
	if (fDoClr) dwClr = this->dwClr;
}


std::string C4MarkupTagColor::OpeningTag() const
{
	return "<c "s + FormatString("%x", dwClr).c_str() + ">";
}

bool C4Markup::Read(const char **ppText, bool fSkip)
{
	std::unique_ptr<C4MarkupTag> pNewTag;
	// get tag
	const char *szOpen = std::strchr(*ppText, '<');
	if (!szOpen) return false;
	const char *szClose = std::strchr(szOpen + 1, '>');
	if (!szClose) return false;
	std::string_view Tag(szOpen + 1, szClose - szOpen - 1);
	size_t iTagLen = Tag.size();
	// split tag to name and pars
	std::string_view Pars; bool fPars = false;
	size_t iSPos = Tag.find(' ');
	if (iSPos != std::string_view::npos)
	{
		Pars = Tag.substr(iSPos + 1);
		Tag = Tag.substr(0, iSPos);
		fPars = true;
	}
	// closing tag?
	if (!Tag.empty() && Tag[0]=='/')
	{
		// no parameters
		if (fPars) return false;
		if (!fSkip)
		{
			// is this the tag to be closed?
			if (Tags.empty()) return false;
			if (Tag.substr(1) != Tags.back()->TagName()) return false;
			// close it
			Tags.pop_back();
		}
	}
	// italic
	else if (Tag == "i")
	{
		// no parameters
		if (fPars) return false;
		// create italic tag
		if (!fSkip) pNewTag=std::make_unique<C4MarkupTagItalic>();
	}
	// colored
	else if (Tag == "c")
	{
		// no parameters?
		if (!fPars) return false;
		int iParLen = Pars.size();
		if (iParLen>8) return false;
		if (!fSkip)
		{
			// get color value by parameter
			uint32_t dwClr=0;
			for (int i=0; i<iParLen; ++i)
			{
				uint8_t b;
				if (Pars[i]>='0' && Pars[i]<='9') b=Pars[i]-'0';
				else if (Pars[i]>='a' && Pars[i]<='f') b=Pars[i]-'a'+10;
				else return false;
				dwClr|=(b<<((iParLen-i-1)*4));
			}
			// adjust alpha if not given
			if (iParLen<=6) dwClr|=0xff000000;
			// create color tag
			pNewTag=std::make_unique<C4MarkupTagColor>(dwClr);
		}
	}
	// unknown tag
	else return false;
	// add created tag
	if (pNewTag) Tags.push_back(std::move(pNewTag));
	// advance past tag
	*ppText+=iTagLen+2;
	// success
	return true;
}



bool C4Markup::SkipTags(const char **ppText)
{
	// read tags as long as found
	while (**ppText=='<') if (!Read(ppText, true)) break;
	// return whether end is reached
	return !**ppText;
}


std::string C4Markup::ClosingTags() const
{
	std::string result;
	for (auto tag = Tags.rbegin(); tag != Tags.rend(); ++tag)
		result += (*tag)->ClosingTag();
	return result;
}

std::string C4Markup::OpeningTags() const
{
	std::string result;
	for (const auto &tag : Tags)
		result += tag->OpeningTag();
	return result;
}

bool C4Markup::StripMarkup(char *szText)
{
	// skip any tags and inline-images
	C4Markup mkup(false);
	const char *szRead = szText, *szPos2;
	do
	{
		mkup.SkipTags(&szRead);
		if (szRead[0] == '{' && szRead[1] == '{' && szRead[2] != '{') // skip at {{{, because {{{id}} should be parsed as { {{id}} }.
		{
			if ((szPos2 = SSearch(szRead+2, "}}")))
				// valid {{blub}}-tag
				szRead = szPos2;
			else
				// invalid {{-tag
				szRead += 2;
		}
		else if (szRead[0] == '}' && szRead[1] == '}')
			// invalid }}-tag
			szRead += 2;
	}
	while ((*szText++ = *szRead++));
	return szText != szRead;
}

bool C4Markup::StripMarkup(std::string &text)
{
	// Stripping only ever shortens the text
	bool stripped = StripMarkup(text.data());
	text.resize(std::strlen(text.c_str()));
	return stripped;
}

