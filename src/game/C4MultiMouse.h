/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#ifndef INC_C4MultiMouse
#define INC_C4MultiMouse

#include <array>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

class C4RawMouse;
class C4Surface;

class C4MultiMouse
{
public:
	using DeviceHandle = uintptr_t;
	using DeviceList = std::map<DeviceHandle, std::string>;

	explicit C4MultiMouse(C4Game &game);
	~C4MultiMouse();
	void PrepareStartup();
	void TryStart();
	void Clear();
	void PlayerJoined(int32_t id);
	void PlayerRemoved(int32_t id);
	void Poll();
	void Execute();
	void DoMoveInput();
	void ClearPointers(C4Object *object);
	void Draw(C4Surface *surface);

	bool IsActive() const { return backend != nullptr; }
	bool IsSelecting() const { return selecting; }
	bool OwnsGameplay() const { return has_mouse_players && !devices.empty(); }
	bool PausesGame() const;
	bool UsesRawInput() const;
	bool CanReassign() const;
	bool Reassign();
	C4MouseControl *GetControl(int32_t player) const;

	// Called by the platform backend on the main thread.
	void UpdateDevices(const DeviceList &attached);
	void Input(DeviceHandle handle, int32_t x, int32_t y, bool absolute, int32_t button, uint32_t flags);

private:
	struct Device
	{
		struct Click
		{
			std::chrono::steady_clock::time_point time;
			int32_t x, y;
		};

		std::string id;
		int32_t player_id{0};
		int32_t x{0}, y{0};
		bool positioned{false};
		std::unique_ptr<C4MouseControl> control;
		std::array<std::optional<uint32_t>, 5> held_buttons;
		std::array<std::optional<Click>, 5> last_click;
	};

	C4Game &game;
	enum class StartupDevices { Unchecked, Sufficient, Insufficient };
	std::unique_ptr<C4RawMouse> backend;
	std::vector<int32_t> local_player_ids;
	std::map<DeviceHandle, Device> devices;
	bool selecting{false};
	bool reassigning{false};
	bool routing_input{false};
	bool has_mouse_players{false};
	StartupDevices startup_devices{StartupDevices::Unchecked};
	bool waiting_for_arrival_click{false};

	void UpdateAssignments(bool devices_arrived = false);
	void Assign(Device &device, C4Player &player);
	void ReleaseButtons(Device &device);
	void PositionInViewport(Device &device);
};

#endif
