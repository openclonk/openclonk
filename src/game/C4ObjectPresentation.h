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

// Synchronous lifecycle notifications. Callers may invalidate handles or
// destroy the object immediately after a notification returns.
class C4ObjectPresentation
{
public:
	virtual ~C4ObjectPresentation() = default;
	virtual void InitAudibility(C4Object &object) = 0;
	virtual void ReleaseParticles(C4Object &object) = 0;
	virtual void ShowBirthday(C4Object &object, int age) = 0;
	virtual void ClearMessages(C4Object &object) = 0;
	virtual void ClearSound(C4Object &object) = 0;
	virtual void ClearInputAndUI(C4Object &object) = 0;
	virtual void RemoveLight(C4Object &object) = 0;
};

class C4GameObjectPresentation final : public C4ObjectPresentation
{
public:
	C4GameObjectPresentation(C4Game &game, C4Application &app) : game(game), app(app) {}

	void InitAudibility(C4Object &object) override;
	void ReleaseParticles(C4Object &object) override;
	void ShowBirthday(C4Object &object, int age) override;
	void ClearMessages(C4Object &object) override;
	void ClearSound(C4Object &object) override;
	void ClearInputAndUI(C4Object &object) override;
	void RemoveLight(C4Object &object) override;

private:
	C4Game &game;
	C4Application &app;
};
