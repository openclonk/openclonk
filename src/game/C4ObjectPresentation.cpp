/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#include "C4Include.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4ObjectPresentation.h"

#include "c4group/C4Language.h"
#include "editor/C4Console.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "game/C4Viewport.h"
#include "gui/C4GameMessage.h"
#include "gui/C4MessageInput.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Particles.h"
#include "object/C4Object.h"
#include "platform/C4SoundSystem.h"

void C4GameObjectPresentation::InitAudibility(C4Object &object)
{
	object.Audible = app.Viewports.GetAudibility(object.GetX(), object.GetY(), &object.AudiblePan, 0, &object.AudiblePlayer);
}

void C4GameObjectPresentation::ReleaseParticles(C4Object &object)
{
	game.Particles.ReleaseParticleList(object.FrontParticles, object.BackParticles);
	object.FrontParticles = object.BackParticles = nullptr;
}

void C4GameObjectPresentation::ShowBirthday(C4Object &object, int age)
{
	GameMsgObject(FormatString(LoadResStr("IDS_OBJ_BIRTHDAY"), object.GetName(), age).c_str(), &object);
	StartSoundEffect("UI::Trumpet", false, 100, &object);
}

void C4GameObjectPresentation::ClearMessages(C4Object &object)
{
	game.Messages.ClearPointers(&object);
}

void C4GameObjectPresentation::ClearSound(C4Object &object)
{
	app.SoundSystem.ClearPointers(&object);
}

void C4GameObjectPresentation::ClearInputAndUI(C4Object &object)
{
	game.MessageInput.ClearPointers(&object);
	app.Console.ClearPointers(&object);
	game.MouseControl.ClearPointers(&object);
	game.MultiMouse.ClearPointers(&object);
	if (game.ScriptGuiRoot) game.ScriptGuiRoot->ClearPointers(&object);
}

void C4GameObjectPresentation::RemoveLight(C4Object &object)
{
	game.Landscape.ClearPointers(&object);
}
