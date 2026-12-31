/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#include "C4Include.h"
#include "game/C4MultiMouse.h"

#include "control/C4GameControl.h"
#include "control/C4PlayerInfo.h"
#include "game/C4Application.h"
#include "game/C4FullScreen.h"
#include "game/C4Game.h"
#include "game/C4Viewport.h"
#include "graphics/C4Draw.h"
#include "graphics/C4GraphicsResource.h"
#include "gui/C4Gui.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "network/C4Network2.h"
#include "platform/C4RawMouse.h"
#include "platform/C4SoundSystem.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

namespace
{
constexpr std::array<int32_t, 5> buttons_down{
	C4MC_Button_LeftDown, C4MC_Button_RightDown, C4MC_Button_MiddleDown, C4MC_Button_X1Down, C4MC_Button_X2Down};
constexpr std::array<int32_t, 5> buttons_up{
	C4MC_Button_LeftUp, C4MC_Button_RightUp, C4MC_Button_MiddleUp, C4MC_Button_X1Up, C4MC_Button_X2Up};
constexpr std::array<int32_t, 5> buttons_double{
	C4MC_Button_LeftDouble, C4MC_Button_RightDouble, C4MC_Button_MiddleDouble, C4MC_Button_X1Double, C4MC_Button_X2Double};
}

C4MultiMouse::C4MultiMouse(C4Game &game) : game(game) {}
C4MultiMouse::~C4MultiMouse() = default;

void C4MultiMouse::PrepareStartup()
{
	auto &app = C4Application::Instance();
	if (app.isEditor || !app.FullScreen.Active || app.Control.NoInput()) return;
	auto *infos = game.PlayerInfos.GetInfoByClientID(app.Control.ClientID());
	if (!infos) return;
	for (int32_t i = 0; i < infos->GetPlayerCount(); ++i)
	{
		const auto *info = infos->GetPlayerInfo(i);
		if (info->GetType() == C4PT_User && !info->IsRemoved())
			local_player_ids.push_back(info->GetID());
	}
	if (local_player_ids.size() < 2) local_player_ids.clear();
}

void C4MultiMouse::TryStart()
{
	if (local_player_ids.empty() || backend) return;
	int32_t joined = 0;
	bool wants_mouse = false;
	for (auto id : local_player_ids)
	{
		const auto *info = game.PlayerInfos.GetPlayerInfoByID(id);
		if (info && info->HasJoinPending()) return;
		if (const auto *player = game.Players.GetByInfoID(id); player && player->LocalControl)
		{
			++joined;
			wants_mouse |= player->WantsIndependentMouse();
		}
	}
	if (joined >= 2 && wants_mouse)
		backend = C4RawMouse::Create(*this);
	if (!backend) local_player_ids.clear();
	else Poll();
}

void C4MultiMouse::Clear()
{
	backend.reset();
	devices.clear();
	local_player_ids.clear();
	selecting = reassigning = routing_input = has_mouse_players = false;
	startup_devices = StartupDevices::Unchecked;
	waiting_for_arrival_click = false;
}

void C4MultiMouse::PlayerJoined(int32_t id)
{
	// PrepareStartup already registered the initial players. Late joins have
	// a viewport now, so they can claim a free mouse in the running session.
	if (!backend || std::ranges::find(local_player_ids, id) != local_player_ids.end()) return;
	local_player_ids.push_back(id);
	UpdateAssignments();
}

void C4MultiMouse::PlayerRemoved(int32_t id)
{
	if (std::erase(local_player_ids, id) && backend) UpdateAssignments();
}

bool C4MultiMouse::PausesGame() const
{
	return selecting && !C4Application::Instance().Network.isEnabled();
}

bool C4MultiMouse::UsesRawInput() const
{
	const auto &app = C4Application::Instance();
	return OwnsGameplay() && game.IsRunning && app.Active && !app.pGUI->BlocksGameplayMouse()
	       && !app.FullScreen.MainMenu;
}

bool C4MultiMouse::CanReassign() const
{
	if (!game.IsRunning || selecting || devices.empty()) return false;
	// Even a single mouse can be handed to another local player.
	return std::ranges::count_if(local_player_ids, [&](int32_t id)
	{
		auto *player = game.Players.GetByInfoID(id);
		return player && player->LocalControl && player->WantsIndependentMouse()
		       && C4Application::Instance().Viewports.GetViewport(player->Number);
	}) >= 2;
}

bool C4MultiMouse::Reassign()
{
	if (!CanReassign()) return false;
	for (auto *player = game.Players.First; player; player = player->Next)
		if (player->LocalControl && player->Menu.IsActive()) player->Menu.Close(true);
	for (auto &[handle, device] : devices)
	{
		ReleaseButtons(device);
		device.control.reset();
		device.player_id = 0;
		device.positioned = false;
	}
	reassigning = true;
	UpdateAssignments();
	return true;
}

void C4MultiMouse::Poll()
{
	if (!backend) return;
	if (routing_input && (!UsesRawInput() || !backend->HasFocus()))
		for (auto &[handle, device] : devices) ReleaseButtons(device);
	backend->Poll();
	if (!selecting && UsesRawInput())
		for (auto &[handle, device] : devices)
			if (device.control && !device.control->HasPosition()) PositionInViewport(device);
	routing_input = UsesRawInput() && backend->HasFocus();
}

void C4MultiMouse::UpdateDevices(const DeviceList &attached)
{
	for (auto it = devices.begin(); it != devices.end();)
	{
		auto found = attached.find(it->first);
		if (found != attached.end() && found->second == it->second.id)
		{
			++it;
			continue;
		}
		ReleaseButtons(it->second);
		it = devices.erase(it);
	}
	bool devices_arrived = false;
	for (const auto &[handle, id] : attached)
	{
		auto [it, added] = devices.try_emplace(handle);
		if (added)
		{
			it->second.id = id;
			devices_arrived = true;
		}
	}
	UpdateAssignments(devices_arrived);
}

void C4MultiMouse::UpdateAssignments(bool devices_arrived)
{
	auto &viewports = C4Application::Instance().Viewports;
	std::vector<C4Player *> eligible_players;
	for (auto id : local_player_ids)
	{
		auto *player = game.Players.GetByInfoID(id);
		if (player && player->LocalControl)
		{
			if (player->WantsIndependentMouse() && viewports.GetViewport(player->Number))
				eligible_players.push_back(player);
			player->MouseControl = false;
		}
	}
	has_mouse_players = !eligible_players.empty();
	const bool first_assignment = startup_devices == StartupDevices::Unchecked;
	if (first_assignment)
		startup_devices = devices.size() < eligible_players.size()
		                  ? StartupDevices::Insufficient : StartupDevices::Sufficient;
	if (devices.empty())
	{
		selecting = reassigning = waiting_for_arrival_click = false;
		// Even when Raw Input reports no individual devices, the system
		// cursor may still deliver mouse events. Fall back to single-mouse
		// control for the first eligible player.
		if (has_mouse_players)
		{
			auto *player = eligible_players.front();
			player->MouseControl = true;
			if (!game.MouseControl.IsActive() || game.MouseControl.GetPlayer() != player->Number)
				game.MouseControl.Init(player->Number);
		}
		return;
	}

	// Remove players from this list as we restore their existing assignments.
	auto unassigned_players = eligible_players;
	std::vector<Device *> unassigned_devices;
	for (auto &[handle, device] : devices)
	{
		if (device.control)
		{
			auto player = std::ranges::find(unassigned_players, device.player_id, &C4Player::ID);
			if (player != unassigned_players.end())
			{
				(*player)->MouseControl = true;
				unassigned_players.erase(player);
				continue;
			}
			ReleaseButtons(device);
			device.control.reset();
			device.player_id = 0;
		}
		unassigned_devices.push_back(&device);
	}
	for (auto player = unassigned_players.begin(); !reassigning && player != unassigned_players.end();)
	{
		auto mouse = std::ranges::find_if(unassigned_devices, [&](const Device *device)
		{
			return device->id == (*player)->PrefMouseDevice;
		});
		if (mouse == unassigned_devices.end())
		{
			++player;
			continue;
		}
		Assign(**mouse, **player);
		unassigned_devices.erase(mouse);
		player = unassigned_players.erase(player);
	}

	const bool was_selecting = selecting;
	selecting = !unassigned_players.empty() && !unassigned_devices.empty();
	// Give a newly connected mouse its own selection step when a player
	// started without one. A saved pairing has already been restored above.
	if (selecting && devices_arrived && !first_assignment && startup_devices == StartupDevices::Insufficient)
		waiting_for_arrival_click = true;
	if (!waiting_for_arrival_click && unassigned_players.size() == 1 && unassigned_devices.size() == 1)
	{
		Assign(*unassigned_devices.front(), *unassigned_players.front());
		selecting = false;
	}
	if (!selecting) reassigning = waiting_for_arrival_click = false;

	if (selecting && !was_selecting)
		for (auto &[handle, device] : devices) ReleaseButtons(device);

	const auto &area = viewports.GetViewportArea();
	int32_t index = 0;
	for (auto &[handle, device] : devices)
	{
		++index;
		if (!device.positioned && area.Wdt > 0 && area.Hgt > 0)
		{
			device.x = area.X + area.Wdt * index / (devices.size() + 1);
			device.y = area.Y + area.Hgt / 2;
			device.positioned = true;
		}
		if (!selecting && device.control && (was_selecting || !device.control->HasPosition()))
			PositionInViewport(device);
	}
}

void C4MultiMouse::Assign(Device &device, C4Player &player)
{
	device.player_id = player.ID;
	device.control = std::make_unique<C4MouseControl>();
	device.control->Init(player.Number, true);
	player.MouseControl = true;
	player.RememberMouse(device.id);
}

void C4MultiMouse::ReleaseButtons(Device &device)
{
	auto *player = game.Players.GetByInfoID(device.player_id);
	if (device.control && player && player->Number == device.control->GetPlayer())
	{
		device.control->CancelButtons(buttons_up, device.held_buttons);
		if (game.ScriptGuiRoot) game.ScriptGuiRoot->CancelMousePress(player->Number);
	}
	device.held_buttons = {};
	device.last_click = {};
}

void C4MultiMouse::PositionInViewport(Device &device)
{
	auto *viewport = C4Application::Instance().Viewports.GetViewport(device.control->GetPlayer());
	if (!viewport || !viewport->last_game_draw_cgo.Surface) return;
	const auto rect = viewport->GetOutputRect();
	if (!rect.Contains(device.x, device.y))
	{
		device.x = rect.x + rect.Wdt / 2;
		device.y = rect.y + rect.Hgt / 2;
	}
	device.control->Move(C4MC_Button_None, device.x - rect.x, device.y - rect.y, 0);
}

void C4MultiMouse::Input(DeviceHandle handle, int32_t x, int32_t y, bool absolute, int32_t button, uint32_t flags)
{
	auto it = devices.find(handle);
	if (it == devices.end() || !UsesRawInput()) return;
	auto &device = it->second;
	auto &viewports = C4Application::Instance().Viewports;
	if (selecting)
	{
		const auto &area = viewports.GetViewportArea();
		if (area.Wdt <= 0 || area.Hgt <= 0) return;
		device.x = std::clamp<int64_t>(absolute ? x : int64_t(device.x) + x, area.X, area.X + area.Wdt - 1);
		device.y = std::clamp<int64_t>(absolute ? y : int64_t(device.y) + y, area.Y, area.Y + area.Hgt - 1);
		if (device.control || std::ranges::find(buttons_down, button) == buttons_down.end()) return;
		for (auto *viewport = viewports.GetFirstViewport(); viewport; viewport = viewport->GetNext())
		{
			if (!viewport->GetOutputRect().Contains(device.x, device.y)) continue;
			auto *player = game.Players.Get(viewport->GetPlayer());
			if (player && !player->MouseControl && player->WantsIndependentMouse()
			    && std::ranges::find(local_player_ids, player->ID) != local_player_ids.end())
			{
				// A manual handoff must survive a restart, regardless of join order.
				for (auto id : local_player_ids)
				{
					auto *previous = game.Players.GetByInfoID(id);
					if (previous && previous != player && previous->LocalControl && previous->PrefMouseDevice == device.id)
						previous->RememberMouse({});
				}
				Assign(device, *player);
				StartSoundEffect("Objects::Connect");
				waiting_for_arrival_click = false;
				UpdateAssignments();
			}
			break;
		}
		return;
	}
	if (!device.control) return;
	auto *viewport = viewports.GetViewport(device.control->GetPlayer());
	if (!viewport || !viewport->last_game_draw_cgo.Surface) return;
	const auto rect = viewport->GetOutputRect();
	if (rect.Wdt <= 0 || rect.Hgt <= 0) return;
	device.x = std::clamp<int64_t>(absolute ? x : int64_t(device.x) + x, rect.x, rect.x + rect.Wdt - 1);
	device.y = std::clamp<int64_t>(absolute ? y : int64_t(device.y) + y, rect.y, rect.y + rect.Hgt - 1);
	for (size_t i = 0; i < buttons_down.size(); ++i)
	{
		if (button == buttons_down[i])
		{
			device.held_buttons[i] = flags;
			auto &last_click = device.last_click[i];
			const auto now = std::chrono::steady_clock::now();
			if (last_click && now - last_click->time <= std::chrono::milliseconds(500)
			    && std::abs(device.x - last_click->x) <= 4 && std::abs(device.y - last_click->y) <= 4)
			{
				button = buttons_double[i];
				last_click.reset();
			}
			else
			{
				last_click = Device::Click{now, device.x, device.y};
			}
			break;
		}
		if (button != buttons_up[i]) continue;
		// A release after clicking to assign a device belongs to the selection screen.
		if (!device.held_buttons[i]) return;
		device.held_buttons[i].reset();
		break;
	}
	device.control->Move(button, device.x - rect.x, device.y - rect.y, flags);
}

C4MouseControl *C4MultiMouse::GetControl(int32_t player) const
{
	for (const auto &[handle, device] : devices)
		if (device.control && device.control->GetPlayer() == player) return device.control.get();
	return nullptr;
}

void C4MultiMouse::Execute()
{
	if (!routing_input || !UsesRawInput() || selecting) return;
	for (auto &[handle, device] : devices)
		if (device.control && device.control->HasPosition()) device.control->Execute();
}

void C4MultiMouse::DoMoveInput()
{
	if (!routing_input || !UsesRawInput() || selecting) return;
	for (auto &[handle, device] : devices)
		if (device.control && device.control->HasPosition()) device.control->DoMoveInput();
}

void C4MultiMouse::ClearPointers(C4Object *object)
{
	for (auto &[handle, device] : devices)
		if (device.control) device.control->ClearPointers(object);
}

void C4MultiMouse::Draw(C4Surface *surface)
{
	if (!selecting || C4Application::Instance().pGUI->BlocksGameplayMouse()) return;
	auto &app = C4Application::Instance();
	const auto &area = app.Viewports.GetViewportArea();
	ZoomDataStackItem zoom(0, 0, 1.0f);
	auto *draw = app.pDraw;
	const auto now = C4TimeMilliseconds::Now();
	const bool flash = (now.AsInt() / 350) % 2 == 0;
	for (auto *viewport = app.Viewports.GetFirstViewport(); viewport; viewport = viewport->GetNext())
	{
		const auto *player = game.Players.Get(viewport->GetPlayer());
		if (!player || player->MouseControl || !player->WantsIndependentMouse()
		    || std::ranges::find(local_player_ids, player->ID) == local_player_ids.end()) continue;
		const auto rect = viewport->GetOutputRect();
		const int32_t thickness = std::clamp(std::min(rect.Wdt, rect.Hgt) / 20, 4, 14);
		if (rect.Wdt < 2 * thickness || rect.Hgt < 2 * thickness) continue;
		const auto [left, top] = std::pair{rect.x, rect.y};
		const int32_t right = left + rect.Wdt - 1, bottom = top + rect.Hgt - 1;
		const uint32_t color = (flash ? 0xff000000u : 0x60000000u) | (player->ColorDw & 0xffffffu);
		draw->DrawBoxDw(surface, left, top, right, top + thickness - 1, color);
		draw->DrawBoxDw(surface, left, bottom - thickness + 1, right, bottom, color);
		draw->DrawBoxDw(surface, left, top + thickness, left + thickness - 1, bottom - thickness, color);
		draw->DrawBoxDw(surface, right - thickness + 1, top + thickness, right, bottom - thickness, color);
	}

	auto &font = app.GraphicsResource.FontTitle;
	const char *message = LoadResStr("IDS_MSG_SELECTMOUSE");
	const int32_t text_width = font.GetTextWidth(message, false);
	const int32_t center = area.X + area.Wdt / 2;
	const int32_t top = area.Y + 20;
	const float scale = std::min(1.0f, std::max(1.0f, area.Wdt - 64.0f) / std::max(1, text_width));
	const int32_t half_width = int32_t(text_width * scale / 2) + 24;
	const int32_t bottom = top + int32_t(font.GetLineHeight() * scale) + 24;
	draw->DrawBoxDw(surface, center - half_width, top, center + half_width, bottom, 0xed122031);
	draw->DrawFrameDw(surface, center - half_width, top, center + half_width, bottom, 0xffa4b7cd);
	draw->TextOut(message, font, scale, surface, center, top + 12, 0xffffffff, ACenter, false);

	const auto &cursor = app.GraphicsResource.fctPlayerMouseCursor;
	const float size = std::clamp(area.Hgt * 0.24f, 88.0f, 180.0f);
	for (const auto &[handle, device] : devices)
	{
		const auto *player = game.Players.GetByInfoID(device.player_id);
		draw->ActivateBlitModulation(player ? (0xff000000u | player->ColorDw) : 0xffffffffu);
		cursor.DrawX(surface, device.x - size / 2, device.y - size / 2, size, size, C4MC_Cursor_Select);
		draw->DeactivateBlitModulation();
	}
}
