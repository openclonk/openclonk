/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005, Sven Eberhardt
 * Copyright (c) 2005-2006, Günther Brammer
 * Copyright (c) 2006, Armin Burgmeier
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

#ifndef INC_STDAPP
#define INC_STDAPP

#include "C4ForbidLibraryCompilation.h"
#include "platform/StdScheduler.h"
#include "platform/StdSync.h"
#include "platform/C4StdInProc.h"

#include <csignal>

#ifdef HAVE_PTHREAD
#include <pthread.h>
#endif

#ifdef USE_SDL_MAINLOOP
#include <SDL3/SDL.h>

const char* KeycodeToString(C4KeyCode code);
#ifdef __APPLE__
// Mac virtual key code (as in NSEvent.keyCode) to key code; 0 if unknown
C4KeyCode MacVirtualKeyToKeyCode(unsigned int mac_key);
// Converts a key code saved by the former Cocoa frontend; other codes are returned unchanged
C4KeyCode ConvertCocoaKeyCode(C4KeyCode code);
#endif
#endif


class C4AbstractApp : public StdScheduler
{
public:
	C4AbstractApp ();
	~C4AbstractApp () override;

	bool Active{false};

	virtual void Clear();

	bool Init(int argc, char * argv[]);
	void Run();
	virtual void Quit();
	// Safe to call from a signal handler: quits in the next main loop iteration
	static void RequestQuit() { QuitRequested = 1; }

	bool GetIndexedDisplayMode(int32_t iIndex, int32_t *piXRes, int32_t *piYRes, int32_t *piBitDepth, int32_t *piRefreshRate, uint32_t iMonitor);
	int32_t GetDisplayRefreshRate(uint32_t iMonitor) const;
	bool SetVideoMode(int iXRes, int iYRes, unsigned int iRefreshRate, unsigned int iMonitor, bool fFullScreen);
	void RestoreVideoMode();
	// Wait for pending window mode changes (e.g. asynchronous fullscreen transition) and apply the final size
	void SyncVideoMode();

	bool DoScheduleProcs(int iTimeout) override;
	bool FlushMessages();
private:
	static volatile std::sig_atomic_t QuitRequested;
public:
#ifdef WITH_QT_EDITOR
	void ProcessQtEvents();
#endif
	C4Window * pWindow{nullptr};
	bool fQuitMsgReceived{false}; // if true, a quit message has been received and the application should terminate

	// Copy the text to the clipboard or the primary selection
	bool Copy(const std::string &text, bool fClipboard = true);
	// Paste the text from the clipboard or the primary selection
	std::string Paste(bool fClipboard = true);
	// Is there something in the clipboard?
	bool IsClipboardFull(bool fClipboard = true);
	// a command from stdin
	virtual void OnCommand(const char *szCmd) = 0; // callback
	// Callback from SetVideoMode
	virtual void OnResolutionChanged(unsigned int iXRes, unsigned int iYRes) = 0;
	// Callback invoked right before presenting the primary surface (for screen capture / debug actions)
	virtual void OnBeforePageFlip(class C4Surface *surface) {}
	// Keyboard layout changed
	virtual void OnKeyboardLayoutChanged() = 0;
	// notify user to get back to the program
	void NotifyUserIfInactive();
	void MessageDialog(const char * message);
	const char *GetLastError() { return sLastError.c_str(); }
	void Error(const char * m) { sLastError = m; }

#ifdef _WIN32
private:
	HINSTANCE hInstance{nullptr};
	DWORD idMainThread; // ID of main thread that initialized the app

public:
	void SetInstance(HINSTANCE hInst) { hInstance = hInst; }
	HINSTANCE GetInstance() const { return hInstance; }
	bool AssertMainThread()
	{
#  ifdef _DEBUG
		if (idMainThread && idMainThread != ::GetCurrentThreadId())
		{
			assert(false);
			return false;
		}
#  endif
		return true;
	}
#elif defined(OC_PLATFORM_WEB)
	// The browser build runs engine callbacks on a single cooperative thread.
	bool AssertMainThread() { return true; }
#else
	bool AssertMainThread()
	{
		assert(MainThread == pthread_self());
		return MainThread == pthread_self();
	}
	pthread_t MainThread;
#endif

#if defined(USE_SDL_MAINLOOP)
public:
	void HandleSDLEvent(SDL_Event& event);
private:
	void UpdateTextInput();

#elif defined(USE_CONSOLE)
protected:
	C4StdInProc InProc;
#endif

#ifdef __APPLE__
public:
	std::string GetGameDataPath();
#endif


protected:
	std::string sLastError;
	bool fDspModeSet{false};           // true if display mode was changed
	virtual bool DoInit(int argc, char * argv[]) = 0;

	friend class CStdGL;
	friend class CStdGLCtx;
	friend class C4Window;
	friend class C4GtkWindow;
};

#endif // INC_STDAPP
