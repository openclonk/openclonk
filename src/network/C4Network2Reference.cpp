/*
 * OpenClonk, http://www.openclonk.org
 *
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
#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "network/C4Network2Reference.h"

#include "C4Version.h"
#include "control/C4RoundResults.h"
#include "game/C4Application.h"

// *** C4Network2Reference

C4Network2Reference::C4Network2Reference()
		:  GameMode(), NetpuncherGameID(C4NetpuncherID())
{

}

C4Network2Reference::~C4Network2Reference() = default;

void C4Network2Reference::SetSourceAddress(const C4NetIO::EndpointAddress &ip)
{
	source = ip;
	if (iAddrCnt < C4ClientMaxAddr)
		Addrs[++iAddrCnt].SetAddr(ip);
}

void C4Network2Reference::InitLocal()
{
	// Copy all game parameters
	Parameters = C4Game::Active().Parameters;

	// Discard player resources (we don't want these infos in the reference)
	// Add league performance (but only after game end)
	C4ClientPlayerInfos *pClientInfos; C4PlayerInfo *pPlayerInfo;
	int32_t i, j;
	for (i = 0; (pClientInfos = Parameters.PlayerInfos.GetIndexedInfo(i)); i++)
		for (j = 0; (pPlayerInfo = pClientInfos->GetPlayerInfo(j)); j++)
		{
			pPlayerInfo->DiscardResource();
			if(C4Game::Active().GameOver)
				pPlayerInfo->SetLeaguePerformance(C4Game::Active().RoundResults.GetLeaguePerformance(pPlayerInfo->GetID()));
		}

	// Special additional information in reference
	Icon = C4Game::Active().C4S.Head.Icon;
	Title.CopyValidated(C4Game::Active().ScenarioTitle);
	GameMode = C4Game::Active().C4S.Game.Mode;
	GameStatus = C4Application::Instance().Network.Status;
	Time = C4Game::Active().Time;
	Frame = C4Game::Active().Clock.FrameCounter;
	StartTime = C4Game::Active().StartTime;
	LeaguePerformance = C4Game::Active().RoundResults.GetLeaguePerformance();
	Comment = C4Config::Active().Network.Comment;
	JoinAllowed = C4Application::Instance().Network.isJoinAllowed();
	ObservingAllowed = C4Application::Instance().Network.isObservingAllowed();
	PasswordNeeded = C4Application::Instance().Network.isPassworded();
	IsEditor = !!C4Application::Instance().isEditor;
	NetpuncherGameID = C4Application::Instance().Network.getNetpuncherGameID();
	NetpuncherAddr = C4Application::Instance().Network.getNetpuncherAddr();
	Statistics = C4Game::Active().RoundResults.GetStatistics();
	Game.Set();

	// Addresses
	C4Network2Client *pLocalNetClient = C4Game::Active().Clients.getLocal()->getNetClient();
	iAddrCnt = pLocalNetClient->getAddrCnt();
	for (i = 0; i < iAddrCnt; i++)
		Addrs[i] = pLocalNetClient->getAddr(i);

}

void C4Network2Reference::SortNullIPsBack()
{
	// Sort all addresses with zero IP to back of list
	int iSortAddrCnt = iAddrCnt;
	for (int i = 0; i < iSortAddrCnt; i++)
		if (Addrs[i].isIPNull())
		{
			C4Network2Address Addr = Addrs[i];
			for (int j = i + 1; j < iAddrCnt; j++)
				Addrs[j - 1] = Addrs[j];
			Addrs[iAddrCnt - 1] = Addr;
			// Correct position
			i--; iSortAddrCnt--;
		}
}

void C4Network2Reference::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkNamingAdapt(Icon,              "Icon",             0));
	pComp->Value(mkNamingAdapt(Title,             "Title",            "No title"));
	pComp->Value(mkNamingAdapt(mkParAdapt(GameMode, StdCompiler::RCT_IdtfAllowEmpty), "GameMode", ""));
	pComp->Value(mkParAdapt(GameStatus, true));
	pComp->Value(mkNamingAdapt(Time,              "Time",             0));
	pComp->Value(mkNamingAdapt(Frame,             "Frame",            0));
	pComp->Value(mkNamingAdapt(StartTime,         "StartTime",        0));
	pComp->Value(mkNamingAdapt(LeaguePerformance, "LeaguePerformance",0));
	pComp->Value(mkNamingAdapt(Comment,           "Comment",          ""));
	pComp->Value(mkNamingAdapt(JoinAllowed,       "JoinAllowed",      true));
	pComp->Value(mkNamingAdapt(ObservingAllowed,  "ObservingAllowed", true));
	pComp->Value(mkNamingAdapt(PasswordNeeded,    "PasswordNeeded",   false));
	pComp->Value(mkNamingAdapt(IsEditor,          "IsEditor",         false));
	pComp->Value(mkNamingAdapt(mkIntPackAdapt(iAddrCnt), "AddressCount", 0));
	iAddrCnt = std::min<uint8_t>(C4ClientMaxAddr, iAddrCnt);
	pComp->Value(mkNamingAdapt(mkArrayAdapt(Addrs, iAddrCnt, C4Network2Address()), "Address"));
	pComp->Value(mkNamingAdapt(Game.sEngineName,      "Game",             "None"));
	pComp->Value(mkNamingAdapt(mkArrayAdaptDM(Game.iVer,0),"Version"    ));
	pComp->Value(mkNamingAdapt(OfficialServer,  "OfficialServer", false));
	pComp->Value(mkNamingAdapt(NetpuncherGameID,  "NetpuncherID", C4NetpuncherID(), false, false));
	pComp->Value(mkNamingAdapt(NetpuncherAddr,  "NetpuncherAddr", "", false, false));
	pComp->Value(mkNamingAdapt(mkParAdapt(Statistics, StdCompiler::RCT_All), "Statistics", "", false, false));

	pComp->Value(Parameters);
}

int32_t C4Network2Reference::getSortOrder() const // Don't go over 100, because that's for the masterserver...
{
	C4GameVersion verThis;
	int iOrder = 0;
	// Official server
	if (isOfficialServer() && !C4Config::Active().Network.UseAlternateServer) iOrder += 50;
	// Joinable
	if (isJoinAllowed() && (getGameVersion() == verThis)) iOrder += 25;
	// League game
	if (Parameters.isLeague()) iOrder += 5;
	// In lobby
	if (getGameStatus().isLobbyActive()) iOrder += 3;
	// No password needed
	if (!isPasswordNeeded()) iOrder += 1;
	// Done
	return iOrder;
}

std::string C4Network2Reference::getGameGoalString() const
{
	if (!GameMode.empty())
	{
		// Prefer to derive string from game mode
		return FormatString("%s: %s", LoadResStr("IDS_MENU_CPGOALS"), GameMode.c_str());
	}
	else
	{
		// If not defined, fall back to goal string
		return Parameters.GetGameGoalString();
	}
}


// *** C4Network2RefServer

C4Network2RefServer::C4Network2RefServer() = default;

C4Network2RefServer::~C4Network2RefServer()
{
	Clear();
}

void C4Network2RefServer::Clear()
{
	C4NetIOTCP::Close();
	pReference.reset();
}

void C4Network2RefServer::SetReference(std::unique_ptr<C4Network2Reference> pNewReference)
{
	CStdLock RefLock(&RefCSec);
	pReference = std::move(pNewReference);
}

void C4Network2RefServer::PackPacket(const C4NetIOPacket &rPacket, StdBuf &rOutBuf)
{
	// Just append the packet
	rOutBuf.Append(rPacket);
}

size_t C4Network2RefServer::UnpackPacket(const StdBuf &rInBuf, const C4NetIO::addr_t &addr)
{
	const char *pData = getBufPtr<char>(rInBuf);
	// Check for complete header
	const char *pHeaderEnd = strstr(pData, "\r\n\r\n");
	if (!pHeaderEnd)
		return 0;
	// Check method (only GET is allowed for now)
	if (!SEqual2(pData, "GET "))
	{
		RespondNotImplemented(addr, "Method not implemented");
		return rInBuf.getSize();
	}
	// Check target
	// TODO
	RespondReference(addr);
	return rInBuf.getSize();
}

void C4Network2RefServer::RespondNotImplemented(const C4NetIO::addr_t &addr, const char *szMessage)
{
	// Send the message
	std::string Data = FormatString("HTTP/1.0 501 %s\r\n\r\n", szMessage);
	Send(C4NetIOPacket(Data.c_str(), Data.size(), false, addr));
	// Close the connection
	Close(addr);
}

void C4Network2RefServer::RespondReference(const C4NetIO::addr_t &addr)
{
	CStdLock RefLock(&RefCSec);
	// Pack
	C4Network2Reference *pRef = pReference.get();
	std::string PacketData(DecompileToBuf<StdCompilerINIWrite>(mkNamingPtrAdapt(pRef, "Reference")));
	// Create header
	std::string Header = FormatString(
	                     "HTTP/1.1 200 Found\r\n"
	                     "Content-Length: %lu\r\n"
	                     "Content-Type: text/plain; charset=UTF-8\r\n"
	                     "Server: " C4ENGINENAME "/" C4VERSION "\r\n"
	                     "\r\n",
	                     static_cast<unsigned long>(PacketData.size()));
	// Send back
	Send(C4NetIOPacket(Header.c_str(), Header.size(), false, addr));
	Send(C4NetIOPacket(PacketData.c_str(), PacketData.size(), false, addr));
	// Close the connection
	Close(addr);
}

// *** C4Network2UpdateClient

bool C4Network2UpdateClient::QueryUpdateURL()
{
	// Perform an Query query
	return Query(nullptr, false);
}

std::optional<std::string> C4Network2UpdateClient::GetUpdateURL()
{
	// Sanity check
	if (isBusy() || !isSuccess()) return std::nullopt;
	// Parse response
	std::string UpdateURL;
	try
	{
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(
		                                     mkNamingAdapt(mkParAdapt(UpdateURL, StdCompiler::RCT_All), "UpdateURL", ""),
		                                     C4ENGINENAME), ResultString);
	}
	catch (const StdCompiler::Exception &pExc)
	{
		SetError(pExc.Msg.c_str());
		return std::nullopt;
	}
	// done; version OK!
	return UpdateURL;
}

std::optional<std::string> C4Network2UpdateClient::GetVersion()
{
	// Sanity check
	if (isBusy() || !isSuccess()) return std::nullopt;
	// Parse response
	std::string Version;
	try
	{
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(
		                                     mkNamingAdapt(mkParAdapt(Version, StdCompiler::RCT_All), "Version", ""),
		                                     C4ENGINENAME), ResultString);
	}
	catch (const StdCompiler::Exception &pExc)
	{
		SetError(pExc.Msg.c_str());
		return std::nullopt;
	}
	// done; version OK!
	return Version;
}

// *** C4Network2RefClient

bool C4Network2RefClient::QueryReferences()
{
	// Perform an Query query
	return Query(nullptr, false);
}

bool C4Network2RefClient::GetReferences(std::vector<std::unique_ptr<C4Network2Reference>> &references)
{
	// Sanity check
	if (isBusy() || !isSuccess()) return false;
	std::vector<std::unique_ptr<C4Network2Reference>> new_references;
	// local update test
	try
	{
		// Create compiler
		StdCompilerINIRead Comp;
		Comp.setInput(ResultString);
		Comp.Begin();
		// Read reference count
		int32_t iRefCount;
		Comp.Value(mkNamingCountAdapt(iRefCount, "Reference"));
		// Create references
		new_references.resize(iRefCount);
		for (auto &reference : new_references)
			reference = std::make_unique<C4Network2Reference>();
		// Get references
		Comp.Value(mkNamingAdapt(mkArrayAdaptMap(new_references.data(), iRefCount,
			[](std::unique_ptr<C4Network2Reference> &reference) -> C4Network2Reference & { return *reference; }), "Reference"));
		// Done
		Comp.End();
	}
	catch (const StdCompiler::Exception &pExc)
	{
		SetError(pExc.Msg.c_str());
		return false;
	}
	// Set source ip
	for (auto &reference : new_references)
		reference->SetSourceAddress(getServerAddress());
	references = std::move(new_references);
	// Done
	ResetError();
	return true;
}

