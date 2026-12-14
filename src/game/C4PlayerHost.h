/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#pragma once

#include <string>

class C4Application;
class C4Game;
class C4Player;

// Synchronous services owned by the session. The roster controls the order
// of notifications relative to script callbacks, unlinking and deletion.
class C4PlayerHost
{
public:
	virtual ~C4PlayerHost() = default;
	virtual void BroadcastRemoval(int number, int team) = 0;
	virtual void EvaluatePlayer(C4Player &player) = 0;
	virtual void PlayerUnlinked(int id) = 0;
	virtual void CloseViewports(int number, bool no_calls) = 0;
	virtual void RefreshMenus() = 0;
	virtual void JoinLocalPlayer(const char *szFilename) = 0;
	virtual void QueueRemoval(int number, bool disconnect) = 0;
	virtual bool NetworkEnabled() const = 0;
	virtual int LocalClientID() const = 0;
	virtual bool IsScenarioReplay() const = 0;
	virtual bool IsControlReplay() const = 0;
	virtual std::string TempPath(const char *filename) const = 0;
};

class C4GamePlayerHost final : public C4PlayerHost
{
	C4Game &game;
	C4Application &app;
public:
	C4GamePlayerHost(C4Game &game, C4Application &app) : game(game), app(app) {}

	void BroadcastRemoval(int number, int team) override;
	void EvaluatePlayer(C4Player &player) override;
	void PlayerUnlinked(int id) override;
	void CloseViewports(int number, bool no_calls) override;
	void RefreshMenus() override;
	void JoinLocalPlayer(const char *szFilename) override;
	void QueueRemoval(int number, bool disconnect) override;
	bool NetworkEnabled() const override;
	int LocalClientID() const override;
	bool IsScenarioReplay() const override;
	bool IsControlReplay() const override;
	std::string TempPath(const char *filename) const override;
};
