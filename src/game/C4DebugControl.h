/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Live IPC control socket for autonomous and collaborative debugging/editing */

#ifndef INC_C4DebugControl
#define INC_C4DebugControl

#include <cstdint>
#include <string>

class C4Surface;

class C4DebugControl
{
public:
	static C4DebugControl &Get();

	// Configure socket endpoint from CLI (--control-socket=<path|tcp:host:port>).
	void SetEndpoint(const std::string &endpoint);
	bool HasEndpoint() const { return !endpoint.empty(); }

	// Bind and start listening (called once engine init completes).
	bool Start();
	// Stop listening, notify any waiting clients, and unlink unix socket if created.
	void Shutdown();

	// Poll socket for incoming connections and JSON-line commands (main thread, safe while paused).
	void Poll(const char *app_state_name, int32_t render_frame);

	// Called from C4Application::GameTick() right after Game.Execute() to advance step requests.
	void OnAfterGameTick();

	// Called from C4Application::OnBeforePageFlip() to fulfill pending screen capture requests.
	void OnBeforePageFlip(C4Surface *surface, int32_t render_frame);

	// Called from C4Application::Draw() after rendering to fulfill pending world capture requests.
	void OnAfterDraw();

private:
	C4DebugControl() = default;
	~C4DebugControl();
	C4DebugControl(const C4DebugControl &) = delete;
	C4DebugControl &operator=(const C4DebugControl &) = delete;

	std::string endpoint;
};

#endif
