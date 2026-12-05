/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2013-2016, The OpenClonk Team and contributors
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
#ifndef INC_C4UpperBoard
#define INC_C4UpperBoard

#include "graphics/C4Facet.h"

class C4UpperBoard
{
	friend class C4GraphicsSystem;
public:
	C4UpperBoard();
	~C4UpperBoard();
	void Init(C4Facet &cgo);
	void Execute();
	// Height of the upper board as drawn (in GUI coordinates); the board graphics may be higher than C4UpperBoardHeight
	static int32_t GetHeight();
	// Height of the opaque part of the board (in GUI coordinates): the game is drawn below it, so the
	// semi-transparent shadow at the bottom of the board graphics falls onto the game
	static int32_t GetSolidHeight();
protected:
	void Draw(C4Facet &cgo);
	C4Facet Output;
	std::string cTimeString;
	char cTimeString2[64];
	int TextWidth;
	int TextYPosition;
};

#endif
