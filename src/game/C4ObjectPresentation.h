/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#pragma once

class C4Application;
class C4Game;
class C4Object;
class C4ObjectList;
class C4ObjectLink;

// Synchronous lifecycle notifications. Callers may invalidate handles or
// destroy the object immediately after a notification returns.
class C4ObjectPresentation
{
public:
	virtual ~C4ObjectPresentation() = default;
	virtual void ObjectAdded(C4ObjectList &list, C4ObjectLink &link) = 0;
	virtual void ObjectRemoved(C4ObjectList &list, C4ObjectLink &link) = 0;
	virtual void ContainerChanged(C4Object &item, C4Object *previous, C4Object *current) = 0;
	virtual void InitAudibility(C4Object &object) = 0;
	virtual void ReleaseParticles(C4Object &object) = 0;
	virtual void ActionSound(C4Object &object, const char *name, bool start) = 0;
	virtual void PlaySplash(C4Object &object, bool large) = 0;
	virtual void ShowBirthday(C4Object &object, int age) = 0;
	virtual void ClearMessages(C4Object &object) = 0;
	virtual void UpdateLight(C4Object &object) = 0;
	virtual void RemoveLight(C4Object &object) = 0;
};

class C4GameObjectPresentation final : public C4ObjectPresentation
{
public:
	C4GameObjectPresentation(C4Game &game, C4Application &app) : game(game), app(app) {}

	void ObjectAdded(C4ObjectList &list, C4ObjectLink &link) override;
	void ObjectRemoved(C4ObjectList &list, C4ObjectLink &link) override;
	void ContainerChanged(C4Object &item, C4Object *previous, C4Object *current) override;
	void InitAudibility(C4Object &object) override;
	void ReleaseParticles(C4Object &object) override;
	void ActionSound(C4Object &object, const char *name, bool start) override;
	void PlaySplash(C4Object &object, bool large) override;
	void ShowBirthday(C4Object &object, int age) override;
	void ClearMessages(C4Object &object) override;
	void UpdateLight(C4Object &object) override;
	void RemoveLight(C4Object &object) override;

private:
	C4Game &game;
	C4Application &app;
};
