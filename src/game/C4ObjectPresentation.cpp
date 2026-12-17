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
#include "game/C4Application.h"
#include "editor/C4Console.h"
#include "game/C4Game.h"
#include "game/C4Viewport.h"
#include "gui/C4GameMessage.h"
#include "landscape/C4Landscape.h"
#include "landscape/fow/C4FoW.h"
#include "landscape/C4Particles.h"
#include "object/C4Object.h"
#include "platform/C4SoundSystem.h"

void C4GameObjectPresentation::ObjectAdded(C4ObjectList &list, C4ObjectLink &link)
{
	app.Console.ObjectListDlg.OnObjectAdded(&list, &link);
}

void C4GameObjectPresentation::ObjectRemoved(C4ObjectList &list, C4ObjectLink &link)
{
	app.Console.ObjectListDlg.OnObjectRemove(&list, &link);
}

void C4GameObjectPresentation::ContainerChanged(C4Object &item, C4Object *previous, C4Object *current)
{
	app.Console.ObjectListDlg.OnObjectContainerChanged(&item, previous, current);
}

void C4GameObjectPresentation::InitAudibility(C4Object &object)
{
	object.Audible = app.Viewports.GetAudibility(object.GetX(), object.GetY(), &object.AudiblePan, 0, &object.AudiblePlayer);
}

void C4GameObjectPresentation::ReleaseParticles(C4Object &object)
{
	game.Particles.ReleaseParticleList(object.FrontParticles, object.BackParticles);
	object.FrontParticles = object.BackParticles = nullptr;
}

void C4GameObjectPresentation::ActionSound(C4Object &object, const char *name, bool start)
{
	if (start) StartSoundEffect(name, +1, 100, &object);
	else StopSoundEffect(name, &object);
}

void C4GameObjectPresentation::PlaySplash(C4Object &object, bool large)
{
	StartSoundEffect(large ? "Liquids::Splash2" : "Liquids::Splash1", false, 50, &object);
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

void C4GameObjectPresentation::UpdateLight(C4Object &object)
{
	if (game.Landscape.HasFoW()) game.Landscape.GetFoW()->Add(&object);
}

void C4GameObjectPresentation::RemoveLight(C4Object &object)
{
	game.Landscape.ClearPointers(&object);
}
