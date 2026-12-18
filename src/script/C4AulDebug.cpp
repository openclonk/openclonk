/*
 * OpenClonk, http://www.openclonk.org
 *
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

#include "C4Include.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "script/C4AulDebug.h"

#include "C4Version.h"
#include "control/C4GameControl.h"
#include "game/C4Application.h"
#include "gui/C4MessageInput.h"
#include "object/C4Def.h"
#include "object/C4Object.h"
#include "script/C4AulExec.h"

#ifndef NOAULDEBUG

// *** C4AulDebug

C4AulDebug::C4AulDebug()
		: fInit(false), fConnected(false)
{
}

C4AulDebug::~C4AulDebug()
{
	if (pDebug == this) pDebug = nullptr;
}

bool C4AulDebug::InitDebug(const char *szPassword, const char *szHost)
{
	// Create debug object
	auto &exec = C4AulScriptEngine::Active().AulExec;
	if (!pDebug)
	{
		auto debugger = std::make_unique<C4AulDebug>();
		pDebug = debugger.get();
		exec.debugger = std::move(debugger);
	}
	// Initialize
	pDebug->SetPassword(szPassword);
	pDebug->SetAllowed(szHost);
	pDebug->SetEngine(&exec);
	return true;
}

bool C4AulDebug::Listen(uint16_t iPort, bool fWait)
{
	if (!Init(iPort))
		{ LogFatal("C4Aul debugger failed to initialize!"); return false; }
	// Log
	LogF("C4Aul debugger initialized on port %d", iPort);
	// Add to application
	C4Application::Instance().Add(this);
	// Wait for connection
	if (fWait)
	{
		Log("C4Aul debugger waiting for connection...");
		while (!isConnected())
			if (!C4Application::Instance().ScheduleProcs())
				return false;
	}
	// Done
	return true;
}

void C4AulDebug::PackPacket(const C4NetIOPacket &rPacket, StdBuf &rOutBuf)
{
	// Enlarge buffer
	int iSize = rPacket.getSize(),
	            iPos = rOutBuf.getSize();
	rOutBuf.Grow(iSize + 2);
	// Write packet
	rOutBuf.Write(rPacket, iPos);
	// Terminate
	uint8_t *pPos = getMBufPtr<uint8_t>(rOutBuf, iPos + iSize);
	*pPos = '\r'; *(pPos + 1) = '\n';
}

size_t C4AulDebug::UnpackPacket(const StdBuf &rInBuf, const C4NetIO::addr_t &addr)
{
	// Find line separation
	const char *pSep = reinterpret_cast<const char *>(memchr(rInBuf.getData(), '\n', rInBuf.getSize()));
	if (!pSep)
		return 0;
	// Check if it's windows-style separation
	int iSize = pSep - getBufPtr<char>(rInBuf) + 1,
	            iLength = iSize - 1;
	if (iLength && *(pSep - 1) == '\r')
		iLength--;
	// Copy the line
	std::string Buf(getBufPtr<char>(rInBuf), iLength);
	// Password line?
	if (fConnected)
	{
		ProcessLineResult result = ProcessLine(Buf);
		// Send answer
		SendLine(result.okay ? "OK" : "ERR", result.answer.length() > 0 ? result.answer.c_str() : nullptr);
	}
	else if (Password.empty() || Password == Buf)
	{
		fConnected = true;
		SendLine("HLO", "This is " C4ENGINECAPTION ", " C4VERSION);
		Log("C4Aul debugger connected successfully!");
	}
	else
		C4NetIOTCP::Close(PeerAddr);
	// Consume line
	return iSize;
}

bool C4AulDebug::OnConn(const C4NetIO::addr_t &AddrPeer, const C4NetIO::addr_t &AddrConnect, const addr_t *pOwnAddr, C4NetIO *pNetIO)
{
	assert(pNetIO == this);
	// Already have a connection?
	if (fConnected) return false;
	// Check address
	if (!AllowedAddr.IsNull())
		if (AllowedAddr.GetHost() != AddrPeer.GetHost() ||
		    (AllowedAddr.GetPort() && AllowedAddr.GetPort() != AddrPeer.GetPort()))
		{
			LogF("C4AulDebug blocked connection from %s", AddrPeer.ToString().c_str());
			return false;
		}
	// Log
	LogF("C4AulDebug got connection from %s", AddrPeer.ToString().c_str());
	// Accept connection
	PeerAddr = AddrPeer;
	return true;
}

void C4AulDebug::OnDisconn(const C4NetIO::addr_t &AddrPeer, C4NetIO *pNetIO, const char *szReason)
{
	LogF("C4AulDebug lost connection (%s)", szReason);
	fConnected = false;
	eState = DS_Go;
	PeerAddr.Clear();
}

void C4AulDebug::OnPacket(const class C4NetIOPacket &rPacket, C4NetIO *pNetIO)
{
	// Won't get called
}

bool C4AulDebug::SetAllowed(const char *szHost)
{
	// Clear
	AllowedAddr.Clear();
	// No host?
	if (!szHost || !*szHost) return true;
	// Resolve the address
	AllowedAddr.SetAddress(szHost ? szHost : "");
	return !AllowedAddr.IsNull();
}

bool C4AulDebug::Init(uint16_t iPort)
{
	if (fInit) Close();
	if (iPort == EndpointAddress::IPPORT_NONE) return false;

	// Register self as callback for network events
	C4NetIOTCP::SetCallback(this);

	// Start listening
	if (!C4NetIOTCP::Init(iPort))
		return false;

	// Okay
	fInit = true;
	eState = DS_Go;
	return true;
}

bool C4AulDebug::Close()
{
	if (!fInit) return true;
	fInit = fConnected = false;
	return C4NetIOTCP::Close();
}

bool C4AulDebug::Close(const addr_t &addr)
{
	if (!fInit) return true;
	bool success = C4NetIOTCP::Close(addr);
	if (success)
		fInit = fConnected = false;
	return success;
}

void C4AulDebug::OnLog(const char *szLine)
{
	if (!fConnected) return;
	SendLine("LOG", szLine);
}

C4AulDebug::ProcessLineResult C4AulDebug::ProcessLine(const std::string &Line)
{
	// Get command
	std::string Cmd(TextUntil(Line.c_str(), ' '));
	// Get data
	const char *szData = Line.c_str() + Cmd.size();
	if (*szData) szData++;
	// Identify command
	if (EqualsNoCase(Cmd, "HELP"))
		return ProcessLineResult(false, "Yeah, like I'm going to explain that /here/");
	else if (EqualsNoCase(Cmd, "BYE") || EqualsNoCase(Cmd, "QUIT"))
		C4NetIOTCP::Close(PeerAddr);
	else if (EqualsNoCase(Cmd, "SAY"))
		C4Application::Instance().Control.DoInput(CID_Message, std::make_unique<C4ControlMessage>(C4CMT_Normal, szData), CDT_Direct);
	else if (EqualsNoCase(Cmd, "CMD"))
		C4Game::Active().MessageInput.ProcessCommand(szData);
	else if (EqualsNoCase(Cmd, "STP") || EqualsNoCase(Cmd, "S"))
		eState = DS_Step;
	else if (EqualsNoCase(Cmd, "GO") || EqualsNoCase(Cmd, "G"))
		eState = DS_Go;
	else if (EqualsNoCase(Cmd, "STO") || EqualsNoCase(Cmd, "O"))
		eState = DS_StepOver;
	else if (EqualsNoCase(Cmd, "STR") || EqualsNoCase(Cmd, "R"))
		eState = DS_StepOut;
	else if (EqualsNoCase(Cmd, "EXC") || EqualsNoCase(Cmd, "E"))
	{
		C4AulScriptContext* context = pExec->GetContext(pExec->GetContextDepth()-1);
		int32_t objectNum = C4ControlScript::SCOPE_Global;
		if (context && context->Obj && context->Obj->GetObject())
			objectNum = context->Obj->GetObject()->Number;
		C4Application::Instance().Control.DoInput(CID_Script, std::make_unique<C4ControlScript>(szData, objectNum, true), CDT_Decide);
	}
	else if (EqualsNoCase(Cmd, "PSE"))
		if (C4Game::Active().IsPaused())
		{
			C4Game::Active().Unpause();
			return ProcessLineResult(true, "Game unpaused.");
		}
		else
		{
			C4Game::Active().Pause();
			return ProcessLineResult(true, "Game paused.");
		}
	else if (EqualsNoCase(Cmd, "LST"))
	{
		for (C4ScriptHost* script = C4AulScriptEngine::Active().Child0; script; script = script->Next)
		{
			SendLine(RelativePath(script->ScriptName));
		}
	}

	// toggle breakpoint
	else if (EqualsNoCase(Cmd, "TBR"))
	{
		using namespace std;
		// FIXME: this doesn't find functions which were included/appended
		string scriptPath = szData;
		size_t colonPos = scriptPath.find(':');
		if (colonPos == string::npos)
			return ProcessLineResult(false, "Missing line in breakpoint request");
		int line = atoi(&scriptPath[colonPos+1]);
		scriptPath.erase(colonPos);

		C4ScriptHost *script;
		for (script = C4AulScriptEngine::Active().Child0; script; script = script->Next)
		{
			if (EqualsNoCase(RelativePath(script->ScriptName), scriptPath))
				break;
		}

		auto sh = script;
		if (sh)
		{
			C4AulBCC * found = nullptr;
			for (auto script = C4AulScriptEngine::Active().Child0; script; script = script->Next)
			for (C4PropList *props = script->GetPropList(); props; props = props->GetPrototype())
			for (auto fname = props->EnumerateOwnFuncs(); fname; fname = props->EnumerateOwnFuncs(fname))
			{
				C4Value val;
				if (!props->GetPropertyByS(fname, &val)) continue;
				auto func = val.getFunction();
				if (!func) continue;
				auto sfunc = func->SFunc();
				if (!sfunc) continue;
				if (sfunc->pOrgScript != sh) continue;
				for (auto chunk = sfunc->GetCode(); chunk->bccType != AB_EOFN; chunk++)
				{
					if (chunk->bccType == AB_DEBUG)
					{
						int lineOfThisOne = sfunc->GetLineOfCode(chunk);
						if (lineOfThisOne == line)
						{
							found = chunk;
							goto Found;
						}
					}
				}
			}
			Found:
			if (found)
				found->Par.i = !found->Par.i; // activate breakpoint
			else
				return ProcessLineResult(false, "Can't set breakpoint (wrong line?)");
		}
		else
			return ProcessLineResult(false, "Can't find script");
	}
	else if (EqualsNoCase(Cmd, "SST"))
	{
		std::list<std::string>::iterator it = StackTrace.begin();
		for (it++; it != StackTrace.end(); it++)
		{
			SendLine("AT", it->c_str());
		}
		SendLine("EST");
	}
	else if (EqualsNoCase(Cmd, "VAR"))
	{
		
		C4Value *val = nullptr;
		int varIndex;
		C4AulScriptContext* pCtx = pExec->GetContext(pExec->GetContextDepth() - 1);
		if (pCtx)
		{
			if ((varIndex = pCtx->Func->ParNamed.GetItemNr(szData)) != -1)
			{
				val = &pCtx->Pars[varIndex];
			}
			else if ((varIndex = pCtx->Func->VarNamed.GetItemNr(szData)) != -1)
			{
				val = &pCtx->Pars[pCtx->Func->GetParCount() + varIndex];
			}
		}
		const char* typeName = val ? GetC4VName(val->GetType()) : "any";
		std::string output = FormatString("%s %s %s", szData, typeName, val ? val->GetDataString().c_str() : "Unknown");
		SendLine("VAR", output.c_str());
	}
	else
		return ProcessLineResult(false, "Can't do that");
	
	return ProcessLineResult(true, "");
}

bool C4AulDebug::SendLine(const char *szType, const char *szData)
{
	std::string Line = szData ? FormatString("%s %s", szType, szData) : std::string(szType);
	// the packet includes the terminator
	return Send(C4NetIOPacket(Line.c_str(), Line.size() + 1, false, PeerAddr));
}

void C4AulDebug::DebugStep(C4AulBCC *pCPos, C4Value* stackTop)
{
	// Already stopped? Ignore.
	// This means we are doing some calculation with suspended script engine.
	// We do /not/ want to have recursive suspensions...
	if (eState == DS_Stop)
		return;

	// Have break point?
	if (pCPos->Par.i)
		eState = DS_Step;

	int iCallDepth = pExec->GetContextDepth();
	// Stop?
	switch (eState)
	{
		// Continue normally
	case DS_Go: return;

		// Always stop
	case DS_Stop: break;
	case DS_Step: break;

		// Only stop for same level or above
	case DS_StepOver:
		if (iCallDepth > iStepCallDepth)
			return;
		break;

		// Only stop above
	case DS_StepOut:
		if (iCallDepth >= iStepCallDepth)
			return;
		break;
	}
	
	// Get current script context
	C4AulScriptContext *pCtx = pExec->GetContext(iCallDepth-1);

	if (!fConnected)
	{
		// not connected anymore? nevermind
		eState = DS_Go;
		return;
	}
	
	// Maybe got a command in the meantime?
	Execute(0);

	// Let's stop here
	eState = DS_Stop;
	iStepCallDepth = iCallDepth;
	C4Game::Active().HaltCount++;

	// No valid stop position? Just continue
	if (!pCtx)
	{
		C4Game::Active().HaltCount--;
		eState = DS_Step;
		return;
	}

	// Signal
	if (pCPos && pCPos->bccType == AB_DEBUG && pCPos->Par.i)
		SendLine("STP", FormatString("Stopped on breakpoint %d", pCPos->Par.i).c_str());
	else
		SendLine("STP", "Stepped");

	// Position
	ObtainStackTrace(pCtx, pCPos);
	SendLine("POS", StackTrace.front().c_str());

	// Suspend until we get some command
	while (fConnected && eState == DS_Stop)
		if (!C4Application::Instance().ScheduleProcs())
		{
			Close();
			return;
		}

	// Do whatever we've been told.
	C4Game::Active().HaltCount--;
}

void C4AulDebug::ControlScriptEvaluated(const char* script, const char* result)
{
	SendLine("EVR", FormatString("%s=%s", script, result).c_str());
}

const char* C4AulDebug::RelativePath(const std::string &path)
{
	const char* p = path.c_str();
	const char* result = C4Config::Active().AtRelativePath(p);
	if (p != result)
		return result;
	// try path relative to scenario container
	std::string scenarioContainerPath = GetParentPath(C4Game::Active().ScenarioFile.GetName()).value_or(std::string());
	return GetRelativePathS(p, scenarioContainerPath.c_str());
}

void C4AulDebug::ObtainStackTrace(C4AulScriptContext* pCtx, C4AulBCC* pCPos)
{
	StackTrace.clear();
	for (int ctxNum = pExec->GetContextDepth()-1; ctxNum >= 0; ctxNum--)
	{
		C4AulScriptContext* c = pExec->GetContext(ctxNum);
		C4AulBCC* _cpos = c == pCtx ? pCPos : c->CPos;
		if (_cpos)
		{
			StackTrace.push_back(FormatCodePos(c, _cpos));
		}
	}
}

std::string C4AulDebug::FormatCodePos(C4AulScriptContext *pCtx, C4AulBCC *pCPos)
{
	if (pCtx->Func->pOrgScript)
		return FormatString("%s:%d",
		                    RelativePath(pCtx->Func->pOrgScript->ScriptName),
		                    pCtx->Func->GetLineOfCode(pCPos));
	else
		return "(eval)";
}

C4AulDebug * C4AulDebug::pDebug = nullptr;

#endif
