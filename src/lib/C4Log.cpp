/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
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

/* Log file handling */

#include "C4Include.h"
#include "game/C4Application.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#ifdef OC_PLATFORM_WEB
#include <emscripten.h>
#endif
#include "lib/C4Log.h"

#include "c4group/C4Components.h"
#include "editor/C4Console.h"
#include "game/C4GraphicsSystem.h"
#include "graphics/C4Shader.h"
#include "gui/C4GameLobby.h"
#include "lib/C4LogBuf.h"
#include "network/C4Network2.h"
#include "platform/C4Window.h"
#include "script/C4AulDebug.h"

#ifdef HAVE_SYS_FILE_H
#include <sys/file.h>
#endif

#if defined(HAVE_SHARE_H) || defined(_WIN32)
#include <share.h>
#endif

FILE *C4LogFile=nullptr;
FILE *C4ShaderLogFile = nullptr;
time_t C4LogStartTime;
std::string sLogFileName;

std::string sFatalError;

bool OpenLog()
{
	// open
	sLogFileName = C4CFN_Log; int iLog = 2;
#ifdef _WIN32
	while (!(C4LogFile = _fsopen(C4Config::Active().AtUserDataPath(sLogFileName.c_str()), "wt", _SH_DENYWR)))
#elif defined(HAVE_SYS_FILE_H) && !defined(OC_PLATFORM_WEB)
	int fd = 0;
	while (!(fd = open(C4Config::Active().AtUserDataPath(sLogFileName.c_str()), O_WRONLY | O_CREAT, 0644)) || flock(fd, LOCK_EX|LOCK_NB))
#else
	while (!(C4LogFile = fopen(C4Config::Active().AtUserDataPath(sLogFileName.c_str()), "wb")))
#endif
	{
		// Already locked by another instance?
#if !defined(_WIN32) && defined(HAVE_SYS_FILE_H) && !defined(OC_PLATFORM_WEB)
		if (fd) close(fd);
#else
		if (C4LogFile) fclose(C4LogFile);
#endif
		// If the file does not yet exist, the directory is r/o
		// don't go on then, or we have an infinite loop
		if (access(C4Config::Active().AtUserDataPath(sLogFileName.c_str()), 0))
			return false;
		// try different name
		sLogFileName = FormatString(C4CFN_LogEx, iLog++);
	}
#if !defined(_WIN32) && defined(HAVE_SYS_FILE_H) && !defined(OC_PLATFORM_WEB)
	if (ftruncate(fd, 0) != 0) {}
	C4LogFile = fdopen(fd, "wb");
#endif
	// save start time
	time(&C4LogStartTime);
	return true;
}

bool OpenExtraLogs()
{
	// shader log in editor mode (only one file)
	bool success = true;
	if (C4Shader::IsLogging())
	{
#ifdef _WIN32
		C4ShaderLogFile = _fsopen(C4Config::Active().AtUserDataPath(C4CFN_LogShader), "wt", _SH_DENYWR);
#elif defined(HAVE_SYS_FILE_H) && !defined(OC_PLATFORM_WEB)
		C4ShaderLogFile = fopen(C4Config::Active().AtUserDataPath(C4CFN_LogShader), "wb");
		if (C4ShaderLogFile && flock(fileno(C4ShaderLogFile), LOCK_EX | LOCK_NB) != 0)
		{
			DebugLog("Couldn't lock shader log file, closing.");
			fclose(C4ShaderLogFile);
			C4ShaderLogFile = nullptr;
		}
#else
		C4ShaderLogFile = fopen(C4Config::Active().AtUserDataPath(C4CFN_LogShader), "wb");
#endif
		if (!C4ShaderLogFile) success = false;
	}
	return success;
}

bool CloseLog()
{
	// close
	if (C4ShaderLogFile) fclose(C4ShaderLogFile);
	C4ShaderLogFile = nullptr;
	if (C4LogFile) fclose(C4LogFile);
	C4LogFile = nullptr;
	// ok
	return true;
}

int GetLogFD()
{
	if (C4LogFile)
		return fileno(C4LogFile);
	else
		return -1;
}

bool LogSilent(const char *szMessage, bool fConsole)
{
	if (!C4Application::HasInstance() || !C4Application::Instance().AssertMainThread()) return false;
	// security
	if (!szMessage) return false;

	// add timestamp
	time_t timenow; time(&timenow);
	char timestamp[11 + 1];
	strftime(timestamp, sizeof(timestamp), "[%H:%M:%S] ", localtime(&timenow));

	// output until all data is written
	const char *pSrc = szMessage;
	do
	{
		std::string TimeMessage = timestamp;

		// copy rest of message, skip tags
		C4Markup Markup(false);
		while (*pSrc)
		{
			Markup.SkipTags(&pSrc);
			// break on crlf
			while (*pSrc == '\r') pSrc++;
			if (*pSrc == '\n') { pSrc++; break; }
			// copy otherwise
			if (*pSrc) TimeMessage += *pSrc++;
		}
		TimeMessage += '\n';

		// Save into log file
		if (C4LogFile)
		{
			fputs(TimeMessage.c_str(),C4LogFile);
			fflush(C4LogFile);
		}

		// Save into record log file, if available
		if(C4Application::Instance().Control.GetRecord())
		{
			C4Application::Instance().Control.GetRecord()->GetLogFile()->Write(TimeMessage.c_str(), TimeMessage.size());
			#ifdef IMMEDIATEREC
				C4Application::Instance().Control.GetRecord()->GetLogFile()->Flush();
			#endif
		}


#ifdef OC_PLATFORM_WEB
		EM_ASM({ if (Module.onOpenClonkLog) Module.onOpenClonkLog(UTF8ToString($0)); }, TimeMessage.c_str());
#endif

		// Write to console
		if (fConsole)
		{
#if defined(_WIN32)
			// debug: output to VC console when running with debugger
			// Otherwise, print to stdout to allow capturing the log.
			if (IsDebuggerPresent())
				OutputDebugString(GetWideChar(TimeMessage.c_str()));
			else
#endif
			{
				fputs(TimeMessage.c_str(),stdout);
				fflush(stdout);
			}
		}

	}
	while (*pSrc);

	return true;
}

bool LogSilent(const char *szMessage)
{
	return LogSilent(szMessage, false);
}

int iDisableLog = 0;

bool Log(const char *szMessage)
{
	if (!C4Application::HasInstance() || !C4Application::Instance().AssertMainThread()) return false;
	if (iDisableLog) return true;
	// security
	if (!szMessage) return false;

#ifndef NOAULDEBUG
	// Pass on to debugger
	if (C4AulDebug *pDebug = C4AulDebug::GetDebugger())
		pDebug->OnLog(szMessage);
#endif
	// Pass on to console
	C4Application::Instance().Console.Out(szMessage);
	// pass on to lobby
	C4GameLobby::MainDlg *pLobby = C4Application::Instance().Network.GetLobby();
	if (pLobby) pLobby->OnLog(szMessage);

	// Add message to log buffer
	bool fNotifyMsgBoard = false;
	if (C4Application::Instance().GraphicsSystem.MessageBoard)
	{
		C4Application::Instance().GraphicsSystem.MessageBoard->AddLog(szMessage);
		fNotifyMsgBoard = true;
	}

	// log
	LogSilent(szMessage, true);

	// Notify message board
	if (fNotifyMsgBoard) C4Application::Instance().GraphicsSystem.MessageBoard->LogNotify();

	return true;
}

bool LogFatal(const char *szMessage)
{
	if (!szMessage) szMessage = "(null)";
	// add to fatal error message stack - if not already in there (avoid duplication)
	if (sFatalError.find(szMessage) == std::string::npos)
	{
		if (!sFatalError.empty()) sFatalError += '|';
		sFatalError += szMessage;
	}
	// write to log - note that Log might overwrite a static buffer also used in szMessage
	return !!Log(FormatString(LoadResStr("IDS_ERR_FATAL"), szMessage).c_str());
}

void ResetFatalError()
{
	sFatalError.clear();
}

const char *GetFatalError()
{
	return sFatalError.empty() ? nullptr : sFatalError.c_str();
}

bool LogF(const char *strMessage, ...)
{
	va_list args; va_start(args, strMessage);
	std::string message = FormatStringV(strMessage, args);
	va_end(args);
	return Log(message.c_str());
}

bool LogSilentF(const char *strMessage, ...)
{
	va_list args; va_start(args, strMessage);
	std::string message = FormatStringV(strMessage, args);
	va_end(args);
	return LogSilent(message.c_str());
}

bool DebugLog(const char *strMessage)
{
	if (C4Game::HasActive() && C4Game::Active().DebugMode)
		return Log(strMessage);
	else
		return LogSilent(strMessage);
}

bool DebugLogF(const char *strMessage ...)
{
	va_list args; va_start(args, strMessage);
	std::string message = FormatStringV(strMessage, args);
	va_end(args);
	return DebugLog(message.c_str());
}

size_t GetLogPos()
{
	// get current log position
	return FileSize(sLogFileName.c_str());
}

std::optional<std::string> GetLogSection(size_t iStart, size_t iLength)
{
	if (!iLength) return std::string();
	// read section from log file
	std::optional<std::string> BufOrig = LoadFileToString(sLogFileName.c_str());
	if (!BufOrig) return std::nullopt;
	char *szBuf = BufOrig->data();
	size_t iSize = BufOrig->size();
	// reduce to desired buffer section
	if (iStart > iSize) iStart = iSize;
	if (iStart + iLength > iSize) iLength = iSize - iStart;
	szBuf += iStart; szBuf[iLength] = '\0';
	// strip timestamps; convert linebreaks to Clonk-linebreaks '|'
	char *szPosWrite=szBuf; const char *szPosRead=szBuf;
	while (*szPosRead)
	{
		// skip timestamp
		if (*szPosRead == '[')
			while (*szPosRead && *szPosRead != ']') { --iSize; ++szPosRead; }
		// skip whitespace behind timestamp
		if (!*szPosRead) break;
		szPosRead++;
		// copy data until linebreak
		size_t iLen=0;
		while (*szPosRead && *szPosRead != 0x0d && *szPosRead != 0x0a)
			{ ++szPosRead; ++iLen; }
		if (iLen && szPosRead-iLen != szPosWrite) memmove(szPosWrite, szPosRead-iLen, iLen);
		szPosWrite += iLen;
		// skip additional linebreaks
		while (*szPosRead == 0x0d || *szPosRead == 0x0a) ++szPosRead;
		// write a Clonk-linebreak
		if (*szPosRead) *szPosWrite++ = '|';
	}
	// done; create string from data
	return std::string(szBuf, szPosWrite - szBuf);
}

bool ShaderLog(const char *szMessage)
{
	// security
	if (!C4ShaderLogFile) return false;
	if (!C4Application::Instance().AssertMainThread()) return false;
	if (!szMessage) return false;
	// output into shader log file
	fputs(szMessage, C4ShaderLogFile);
	fputs("\n", C4ShaderLogFile);
	fflush(C4ShaderLogFile);
	return true;
}

bool ShaderLogF(const char *strMessage ...)
{
	va_list args; va_start(args, strMessage);
	std::string message = FormatStringV(strMessage, args);
	va_end(args);
	return ShaderLog(message.c_str());
}
