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

/* Global interdependent objects */

#include "C4Include.h"
#include "c4group/C4Language.h"
#include "game/C4Application.h"
#include "script/C4Aul.h"
#include "editor/C4Console.h"
#include "object/C4DefList.h"
#include "game/C4FullScreen.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Game.h"
#include "object/C4GameObjects.h"
#include "c4group/C4LangStringTable.h"
#include "gui/C4MouseControl.h"
#include "network/C4Network2.h"
#include "script/C4PropList.h"
#include "script/C4StringTable.h"
#include "landscape/C4Material.h"
#include "player/C4PlayerList.h"
#include "landscape/C4Weather.h"
#include "landscape/C4Landscape.h"
#include "player/C4RankSystem.h"
#include "landscape/C4MassMover.h"
#include "landscape/C4PXS.h"
#include "gui/C4GameMessage.h"
#include "gui/C4MessageInput.h"

#ifdef _DEBUG
C4Set<C4PropList *> C4PropList::PropLists;
#endif
C4Set<C4PropListNumbered *> C4PropListNumbered::PropLists;
C4Set<C4PropListScript *> C4PropListScript::PropLists;
std::vector<C4PropListNumbered *> C4PropListNumbered::ShelvedPropLists;
int32_t C4PropListNumbered::EnumerationIndex = 0;
C4LangStringTable C4LangStringTable::system_string_table;
C4StringTable  Strings;
C4AulScriptEngine ScriptEngine;
C4Application  Application;
C4Console      Console;
C4FullScreen   FullScreen;
C4MouseControl MouseControl;
C4GameObjects  Objects;
C4DefList      Definitions;
// C4Game::Default, run by Game's constructor, uses these, so they must be
// constructed before Game. Globals in other files may not be constructed yet
// at that point: the order across files is unspecified.
C4MaterialMap MaterialMap;
C4PlayerList Players;
C4Weather Weather;
C4Landscape Landscape;
C4RankSystem DefaultRanks;
C4MassMoverSet MassMover;
C4PXSSystem PXS;
C4GameMessageList Messages;
C4MessageInput MessageInput;
// make sure C4Game reference members are initialized before Game because otherwise they're acccessed in C4Game::Default before initialization
C4GraphicsSystem GraphicsSystem;
C4Game         Game;
C4Network2     Network;

