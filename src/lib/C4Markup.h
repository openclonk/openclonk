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

#ifndef INC_STDMARKUP
#define INC_STDMARKUP

// one markup tag
class C4MarkupTag
{
public:
	C4MarkupTag() = default; // ctor
	virtual ~C4MarkupTag() = default;    // dtor

	virtual void Apply(C4BltTransform &rBltTrf, bool fDoClr, uint32_t &dwClr)=0; // assign markup
	virtual const char *TagName() const = 0;  // get character string for this tag
	virtual std::string OpeningTag() const;   // get opening tag, i.e. "<{TagName()}>"
	virtual std::string ClosingTag() const;   // get closing tag, i.e. "</{TagName()}>"
};

// markup tag for italic text
class C4MarkupTagItalic : public C4MarkupTag
{
public:
	C4MarkupTagItalic() : C4MarkupTag() { } // ctor

	void Apply(C4BltTransform &rBltTrf, bool fDoClr, uint32_t &dwClr) override; // assign markup
	const char *TagName() const override { return "i"; }
};

// markup tag for colored text
class C4MarkupTagColor : public C4MarkupTag
{
private:
	uint32_t dwClr;    // color
public:
	C4MarkupTagColor(uint32_t dwClr) : C4MarkupTag(), dwClr(dwClr) { } // ctor

	void Apply(C4BltTransform &rBltTrf, bool fDoClr, uint32_t &dwClr) override; // assign markup
	const char *TagName() const override { return "c"; }
	std::string OpeningTag() const override;
};

// markup rendering functionality for text
class C4Markup
{
private:
	std::vector<std::unique_ptr<C4MarkupTag>> Tags;  // tag stack
	bool fDoClr;                 // set if color changes should be made (not in text shadow!)

public:
	C4Markup(bool fDoClr) { this->fDoClr=fDoClr; };   // ctor

	bool Read(const char **ppText, bool fSkip=false);   // get markup from text
	bool SkipTags(const char **ppText); // extract markup from text; return whether end is reached
	void Apply(C4BltTransform &rBltTrf, uint32_t &dwClr)  // assign markup to vertices
	{ for (auto &pTag : Tags) pTag->Apply(rBltTrf, fDoClr, dwClr); }
	bool Clean() { return Tags.empty(); } // empty?

	// The following two functions are for splitting a markup string.
	std::string ClosingTags() const; // get all closing tags at the current location
	std::string OpeningTags() const; // get all opening tags at the current location

	static bool StripMarkup(char *szText); // strip any markup codes from given text buffer
	static bool StripMarkup(std::string &text); // strip any markup codes from given text
};
#endif // INC_STDMARKUP
