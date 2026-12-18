/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#pragma once

#include <memory>

class C4MainMenu;
class C4Network2Stats;
class C4PlayerControlDefs;
class C4PropList;
class C4Application;
class C4Game;
class C4Player;

// Synchronous services owned by the session. The roster controls the order
// of notifications relative to script callbacks, unlinking and deletion.
class C4PlayerHost
{
public:
	virtual ~C4PlayerHost() = default;
	virtual std::unique_ptr<C4MainMenu> CreateMenu() = 0;
	virtual C4PlayerControlDefs &ControlDefs() = 0;
	virtual C4Network2Stats *Statistics() const = 0;
	virtual void SetSoundModifier(int number, C4PropList *modifier) = 0;
	enum class JoinFailure { Full, FileInUse, Initialization };
	virtual void LogJoinFailure(JoinFailure reason, int max_players) = 0;
	virtual void LogJoin(const char *name, bool scenario_init) = 0;
	virtual void Pause() = 0;
	virtual void PlayerJoinFinished() = 0;
	virtual int StartupPlayerCount() const = 0;
	virtual int GameTime() const = 0;
	virtual void EvaluatePlayer(C4Player &player) = 0;
	virtual void PlayerUnlinked(int id) = 0;
	virtual void CloseViewports(int number, bool no_calls) = 0;
	virtual void RefreshMenus() = 0;
	virtual bool NetworkEnabled() const = 0;
	virtual bool IsControlReplay() const = 0;
};

class C4GamePlayerHost final : public C4PlayerHost
{
	C4Game &game;
	C4Application &app;
public:
	C4GamePlayerHost(C4Game &game, C4Application &app) : game(game), app(app) {}

	std::unique_ptr<C4MainMenu> CreateMenu() override;
	C4PlayerControlDefs &ControlDefs() override;
	C4Network2Stats *Statistics() const override;
	void SetSoundModifier(int number, C4PropList *modifier) override;
	void LogJoinFailure(JoinFailure reason, int max_players) override;
	void LogJoin(const char *name, bool scenario_init) override;
	void Pause() override;
	void PlayerJoinFinished() override;
	int StartupPlayerCount() const override;
	int GameTime() const override;
	void EvaluatePlayer(C4Player &player) override;
	void PlayerUnlinked(int id) override;
	void CloseViewports(int number, bool no_calls) override;
	void RefreshMenus() override;
	bool NetworkEnabled() const override;
	bool IsControlReplay() const override;
};
