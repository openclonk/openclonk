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
#include "config/C4Config.h"
#include "c4group/C4Language.h"
#include "network/C4Network2IRC.h"

#include "C4Version.h"
#include "game/C4Application.h"
#include "gui/C4Gui.h" // for clearly visi
#include "network/C4InteractiveThread.h"

// Helper for IRC command parameter parsing
std::string ircExtractPar(const char **ppPar)
{
	// No parameter left?
	if (!ppPar || !*ppPar || !**ppPar)
		return std::string();
	// Last parameter?
	std::string Result;
	if (**ppPar == ':')
	{
		// Everything after the double-colon
		Result = *ppPar + 1;
		*ppPar = nullptr;
	}
	else
	{
		// Copy until next space (or end of string)
		Result = TextUntil(*ppPar, ' ');
		// Go over parameters
		*ppPar += Result.size();
		if (**ppPar == ' ')
			(*ppPar)++;
		else
			*ppPar = nullptr;
	}
	// Done
	return Result;
}

// *** C4Network2IRCUser

C4Network2IRCUser::C4Network2IRCUser(const char *szName)
		: Name(szName ? szName : "")
{

}

// *** C4Network2IRCChannel

C4Network2IRCChannel::C4Network2IRCChannel(const char *szName)
		: Name(szName ? szName : ""), pUsers(nullptr), fReceivingUsers(false)
{

}

C4Network2IRCChannel::~C4Network2IRCChannel()
{
	ClearUsers();
}

C4Network2IRCUser *C4Network2IRCChannel::getUser(const char *szName) const
{
	for (C4Network2IRCUser *pUser = pUsers; pUser; pUser = pUser->Next)
		if (SEqual(pUser->getName(), szName))
			return pUser;
	return nullptr;
}

void C4Network2IRCChannel::OnUsers(const char *szUsers, const char *szPrefixes)
{
	// Find actual prefixes
	szPrefixes = SSearch(szPrefixes, ")");
	// Reconstructs the list
	if (!fReceivingUsers)
		ClearUsers();
	while (szUsers && *szUsers)
	{
		// Get user name
		std::string PrefixedName = ircExtractPar(&szUsers);
		// Remove prefix(es)
		const char *szName = PrefixedName.c_str();
		if (szPrefixes)
			while (strchr(szPrefixes, *szName))
				szName++;
		// Copy prefix
		std::string Prefix(PrefixedName.c_str(), szName - PrefixedName.c_str());
		// Add user
		AddUser(szName)->SetPrefix(Prefix.c_str());
	}
	// Set flag the user list won't get cleared again until OnUsersEnd is called
	fReceivingUsers = true;
}

void C4Network2IRCChannel::OnUsersEnd()
{
	// Reset flag
	fReceivingUsers = false;
}

void C4Network2IRCChannel::OnTopic(const char *szTopic)
{
	Topic = szTopic ? szTopic : "";
}

void C4Network2IRCChannel::OnKick(const char *szUser, const char *szComment)
{
	// Remove named user from channel list
	C4Network2IRCUser *pUser = getUser(szUser);
	if (pUser) DeleteUser(pUser);
}

void C4Network2IRCChannel::OnPart(const char *szUser, const char *szComment)
{
	// Remove named user from channel list
	C4Network2IRCUser *pUser = getUser(szUser);
	if (pUser) DeleteUser(pUser);
}

void C4Network2IRCChannel::OnJoin(const char *szUser)
{
	// Add user (do not set prefix)
	if (!getUser(szUser))
		AddUser(szUser);
}

C4Network2IRCUser *C4Network2IRCChannel::AddUser(const char *szName)
{
	// Check if the user already exists
	C4Network2IRCUser *pUser = getUser(szName);
	if (pUser) return pUser;
	// Add to list
	pUser = new C4Network2IRCUser(szName);
	pUser->Next = pUsers;
	pUsers = pUser;
	return pUser;
}

void C4Network2IRCChannel::DeleteUser(C4Network2IRCUser *pUser)
{
	// Unlink
	if (pUser == pUsers)
		pUsers = pUser->Next;
	else
	{
		C4Network2IRCUser *pPrev = pUsers;
		while (pPrev && pPrev->Next != pUser)
			pPrev = pPrev->Next;
		if (pPrev)
			pPrev->Next = pUser->Next;
	}
	// Delete
	delete pUser;
}

void C4Network2IRCChannel::ClearUsers()
{
	while (pUsers)
		DeleteUser(pUsers);
}


// *** C4Network2IRCClient
// Created statically in C4Application.cpp, refer by &Application.IRCClient

C4Network2IRCClient::C4Network2IRCClient() = default;

C4Network2IRCClient::~C4Network2IRCClient()
{
	Close();
}

void C4Network2IRCClient::PackPacket(const C4NetIOPacket &rPacket, StdBuf &rOutBuf)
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

size_t C4Network2IRCClient::UnpackPacket(const StdBuf &rInBuf, const C4NetIO::addr_t &addr)
{
	// Find line separation
	const char *pSep = reinterpret_cast<const char *>(memchr(rInBuf.getData(), '\n', rInBuf.getSize()));
	if (!pSep)
		return 0;
	// Check if it's actually correct separation (rarely the case)
	int iSize = pSep - getBufPtr<char>(rInBuf) + 1,
	            iLength = iSize - 1;
	if (iLength && *(pSep - 1) == '\r')
		iLength--;
	// Copy the line
	std::string Buf(getBufPtr<char>(rInBuf), iLength);
	// Ignore prefix
	const char *pMsg = Buf.c_str();
	std::string Prefix;
	const char *szPrefix = nullptr;
	if (*pMsg == ':')
	{
		Prefix = TextUntil(pMsg + 1, ' ');
		szPrefix = Prefix.c_str();
		pMsg += Prefix.size() + 1;
	}
	// Strip whitespace
	while (*pMsg == ' ')
		pMsg++;
	// Ignore empty message
	if (!*pMsg)
		return iSize;
	// Get command
	std::string Cmd(TextUntil(pMsg, ' '));
	// Precess command
	const char *szParameters = SSearch(pMsg, " ");
	OnCommand(szPrefix, Cmd.c_str(), szParameters ? szParameters : "");
	// Consume the line
	return iSize;
}

bool C4Network2IRCClient::OnConn(const C4NetIO::addr_t &AddrPeer, const C4NetIO::addr_t &AddrConnect, const addr_t *pOwnAddr, C4NetIO *pNetIO)
{
	// Security checks
	if (!fConnecting || fConnected || AddrConnect != ServerAddr) return false;
	CStdLock Lock(&CSec);
	// Save connection data
	fConnected = true;
	fConnecting = false;
	C4Network2IRCClient::PeerAddr = AddrPeer;
	// Send welcome message
	if (!Password.empty())
		Send("PASS", Password.c_str());
	Send("NICK", Nick.c_str());
	Send("USER", FormatString("clonk x x :%s", !RealName.empty() ? RealName.c_str() : " ").c_str());
	// Okay
	return true;
}

void C4Network2IRCClient::OnDisconn(const C4NetIO::addr_t &AddrPeer, C4NetIO *pNetIO, const char *szReason)
{
	fConnected = false;
	// Show a message with the reason
	PushMessage(MSG_Status, "", Nick.c_str(), FormatString(LoadResStr("IDS_MSG_DISCONNECTEDFROMSERVER"), szReason).c_str());
}

void C4Network2IRCClient::OnPacket(const class C4NetIOPacket &rPacket, C4NetIO *pNetIO)
{
	// Won't get called
}

C4Network2IRCChannel *C4Network2IRCClient::getFirstChannel() const
{
	return pChannels;
}

C4Network2IRCChannel *C4Network2IRCClient::getNextChannel(C4Network2IRCChannel *pPrevChan) const
{
	return pPrevChan ? pPrevChan->Next : pChannels;
}

C4Network2IRCChannel *C4Network2IRCClient::getChannel(const char *szName) const
{
	for (C4Network2IRCChannel *pChan = pChannels; pChan; pChan = pChan->Next)
		if (SEqualNoCase(pChan->getName(), szName))
			return pChan;
	return nullptr;
}

void C4Network2IRCClient::ClearMessageLog()
{
	// Clear log
	while (iLogLength)
		PopMessage();
}

void C4Network2IRCClient::MarkMessageLogRead()
{
	// set read marker to last message
	pLogLastRead = pLogEnd;
	iUnreadLogLength = 0;
	// message buffer is smaller for messages already read: Remove old ones
	while (iLogLength > C4NetIRCMaxReadLogLength)
		PopMessage();
}

bool C4Network2IRCClient::Connect(const char *szServer, const char *szNick, const char *szRealName, const char *szPassword, const char *szAutoJoin)
{
	// Already connected? Close connection
	if (fConnecting || fConnected)
		Close();
	// Initialize
	C4NetIOTCP::SetCallback(this);
	if (!Init())
		return false;
	// Resolve address
	ServerAddr.SetAddress(szServer ? szServer : "");
	if (ServerAddr.IsNull())
		{ SetError("Could no resolve server address!"); return false; }
	ServerAddr.SetDefaultPort(6666);
	// Set connection data
	Nick = szNick ? szNick : ""; RealName = szRealName ? szRealName : "";
	Password = szPassword ? szPassword : ""; AutoJoin = szAutoJoin ? szAutoJoin : "";
	// Truncate password
	if (Password.size() > 31)
		Password.resize(31);
	// Start connecting
	if (!C4NetIOTCP::Connect(ServerAddr))
		return false;
	// Reset status data
	Prefixes = "(ov)@+";
	// Okay, let's wait for the connection.
	fConnecting = true;
	return true;
}

bool C4Network2IRCClient::Close()
{
	// Close network
	C4NetIOTCP::Close();
	// Save & Clear channels
	if(pChannels) // Don't override empty
	{
		// It's somewhat weird to loop backward through a singly linked list, but it's necessary to keep the order
		std::string chanstr;
		C4Network2IRCChannel * pChan = pChannels;
		while(pChan->Next)
			pChan = pChan->Next;
		chanstr += pChan->getName();
		while (pChan != pChannels)
		{
			C4Network2IRCChannel * pChanPrev = pChannels;
			while(pChanPrev->Next != pChan)
				pChanPrev = pChanPrev->Next;
			pChan = pChanPrev;
			chanstr += ",";
			chanstr += pChan->getName();
		}
		C4Config::Active().IRC.Channel = chanstr;
	}
	while (pChannels)
		DeleteChannel(pChannels);
	// Clear log
	ClearMessageLog();
	// Reset flags
	fConnected = fConnecting = false;
	return true;
}

bool C4Network2IRCClient::Send(const char *szCommand, const char *szParameters)
{
	if (!fConnected)
		{ SetError("not connected"); return false; }
	// Create message
	std::string Msg;
	if (szParameters)
		Msg = FormatString("%s %s", szCommand, szParameters);
	else
		Msg = szCommand;
	// Send
	return C4NetIOTCP::Send(C4NetIOPacket(Msg.c_str(), Msg.size(), false, PeerAddr));
}

bool C4Network2IRCClient::Quit(const char *szReason)
{
	if (!Send("QUIT", FormatString(":%s", szReason).c_str()))
		return false;
	// Must be last message
	return Close();
}

bool C4Network2IRCClient::Join(const char *szChannel)
{
	// Newbie limitation: can only join channels beginning with #clonk
	if (!C4Config::Active().IRC.AllowAllChannels)
		if (!SWildcardMatchEx(szChannel, "#*clonk*"))
		{
			const char* message = LoadResStr("IDS_ERR_CHANNELNOTALLOWED");
			PushMessage(MSG_Status, "", "", message);
			SetError("Joining this channel not allowed");
			C4Application::Instance().InteractiveThread.ThreadPostAsync<bool>(std::bind(&C4GUI::Screen::ShowMessage, C4Application::Instance().pGUI, message, LoadResStr("IDS_DLG_CHAT"), C4GUI::Ico_Error, static_cast<int32_t* const &>(nullptr)));
			return false;
		}
	return Send("JOIN", szChannel);
}

bool C4Network2IRCClient::Part(const char *szChannel)
{
	return Send("PART", szChannel);
}

bool C4Network2IRCClient::Message(const char *szTarget, const char *szText)
{
	if (!Send("PRIVMSG", FormatString("%s :%s", szTarget, szText).c_str()))
		return false;
	PushMessage(MSG_Message, Nick.c_str(), szTarget, szText);
	return true;
}

bool C4Network2IRCClient::Notice(const char *szTarget, const char *szText)
{
	if (!Send("NOTICE", FormatString("%s :%s", szTarget, szText).c_str()))
		return false;
	PushMessage(MSG_Notice, Nick.c_str(), szTarget, szText);
	return true;
}

bool C4Network2IRCClient::Action(const char *szTarget, const char *szText)
{
	if (!Send("PRIVMSG", FormatString("%s :\1ACTION %s\1", szTarget, szText).c_str()))
		return false;
	PushMessage(MSG_Action, Nick.c_str(), szTarget, szText);
	return true;
}

bool C4Network2IRCClient::ChangeNick(const char *szNewNick)
{
	return Send("NICK", szNewNick);
}

bool C4Network2IRCClient::RegisterNick(const char *szPassword, const char *szMail)
{
	return Send("PRIVMSG", FormatString("NickServ :REGISTER %s %s", szPassword, szMail).c_str());
}

void C4Network2IRCClient::OnCommand(const char *szSender, const char *szCommand, const char *szParameters)
{
	CStdLock Lock(&CSec);
	// Numeric command?
	if (isdigit((unsigned char)*szCommand) && SLen(szCommand) == 3)
	{
		OnNumericCommand(szSender, atoi(szCommand), szParameters);
		return;
	}
	// Sender's nick
	std::string SenderNick;
	if (szSender) SenderNick = TextUntil(szSender, '!');
	// Ping?
	if (SEqualNoCase(szCommand, "PING"))
		Send("PONG", szParameters);
	// Message?
	if (SEqualNoCase(szCommand, "NOTICE") || SEqualNoCase(szCommand, "PRIVMSG"))
	{
		// Get target
		std::string Target = ircExtractPar(&szParameters);
		// Get text
		std::string Text = ircExtractPar(&szParameters);
		// Process message
		OnMessage(SEqualNoCase(szCommand, "NOTICE"), szSender, Target.c_str(), Text.c_str());
	}
	// Channel join?
	if (SEqualNoCase(szCommand, "JOIN"))
	{
		// Get channel
		std::string Channel = ircExtractPar(&szParameters);
		C4Network2IRCChannel *pChan = AddChannel(Channel.c_str());
		// Add user
		pChan->OnJoin(SenderNick.c_str());
		// Myself?
		if (SenderNick == Nick)
			PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_YOUHAVEJOINEDCHANNEL"), Channel.c_str()).c_str());
		else
			PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_HASJOINEDTHECHANNEL"), SenderNick.c_str()).c_str());
	}
	// Channel part?
	if (SEqualNoCase(szCommand, "PART"))
	{
		// Get channel
		std::string Channel = ircExtractPar(&szParameters);
		C4Network2IRCChannel *pChan = AddChannel(Channel.c_str());
		// Get message
		std::string Comment = ircExtractPar(&szParameters);
		// Remove user
		pChan->OnPart(SenderNick.c_str(), Comment.c_str());
		// Myself?
		if (SenderNick == Nick)
		{
			DeleteChannel(pChan);
			PushMessage(MSG_Status, szSender, Nick.c_str(), FormatString(LoadResStr("IDS_MSG_YOUHAVELEFTCHANNEL"), Channel.c_str(), Comment.c_str()).c_str());
		}
		else
			PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_HASLEFTTHECHANNEL"), SenderNick.c_str(), Comment.c_str()).c_str());
	}
	// Kick?
	if (SEqualNoCase(szCommand, "KICK"))
	{
		// Get channel
		std::string Channel = ircExtractPar(&szParameters);
		C4Network2IRCChannel *pChan = AddChannel(Channel.c_str());
		// Get kicked user
		std::string Kicked = ircExtractPar(&szParameters);
		// Get message
		std::string Comment = ircExtractPar(&szParameters);
		// Remove user
		pChan->OnKick(Kicked.c_str(), Comment.c_str());
		// Myself?
		if (Kicked == Nick)
		{
			DeleteChannel(pChan);
			PushMessage(MSG_Status, szSender, Nick.c_str(), FormatString(LoadResStr("IDS_MSG_YOUWEREKICKEDFROMCHANNEL"), Channel.c_str(), Comment.c_str()).c_str());
		}
		else
			PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_WASKICKEDFROMTHECHANNEL"), Kicked.c_str(), Comment.c_str()).c_str());
	}
	// Quit?
	if (SEqualNoCase(szCommand, "QUIT"))
	{
		// Get comment
		std::string Comment = ircExtractPar(&szParameters);
		// Format status message
		std::string Message = FormatString(LoadResStr("IDS_MSG_HASDISCONNECTED"), SenderNick.c_str(), Comment.c_str());
		// Remove him from all channels
		for (C4Network2IRCChannel *pChan = pChannels; pChan; pChan = pChan->Next)
			if (pChan->getUser(SenderNick.c_str()))
			{
				pChan->OnPart(SenderNick.c_str(), "Quit");
				PushMessage(MSG_Status, szSender, pChan->getName(), Message.c_str());
			}
	}
	// Topic change?
	if (SEqualNoCase(szCommand, "TOPIC"))
	{
		// Get channel and topic
		std::string Channel = ircExtractPar(&szParameters);
		std::string Topic = ircExtractPar(&szParameters);
		// Set topic
		AddChannel(Channel.c_str())->OnTopic(Topic.c_str());
		// Message
		PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_CHANGESTHETOPICTO"), SenderNick.c_str(), Topic.c_str()).c_str());
	}
	// Mode?
	if (SEqualNoCase(szCommand, "MODE"))
	{
		// Get all data
		std::string Channel = ircExtractPar(&szParameters);
		std::string Flags = ircExtractPar(&szParameters);
		std::string What = ircExtractPar(&szParameters);
		// Make sure it's a channel
		C4Network2IRCChannel *pChan = getChannel(Channel.c_str());
		if (pChan)
			// Ask for names, because user prefixes might be out of sync
			Send("NAMES", Channel.c_str());
		// Show Message
		PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_SETSMODE"), SenderNick.c_str(), Flags.c_str(), What.c_str()).c_str());
	}
	// Error?
	if (SEqualNoCase(szCommand, "ERROR"))
	{
		// Get message
		std::string Message = ircExtractPar(&szParameters);
		// Push it
		PushMessage(MSG_Server, szSender, Nick.c_str(), Message.c_str());
	}
	// Nickchange?
	if (SEqualNoCase(szCommand, "NICK"))
	{
		// Get new nick
		std::string NewNick = ircExtractPar(&szParameters);
		// Format status message
		std::string Message = FormatString(LoadResStr("IDS_MSG_ISNOWKNOWNAS"), SenderNick.c_str(), NewNick.c_str());
		// Rename on all channels
		for (C4Network2IRCChannel *pChan = pChannels; pChan; pChan = pChan->Next)
			if (pChan->getUser(SenderNick.c_str()))
			{
				pChan->OnPart(SenderNick.c_str(), "Nickchange");
				pChan->OnJoin(NewNick.c_str());
				PushMessage(MSG_Status, szSender, pChan->getName(), Message.c_str());
			}
		// Self?
		if (SenderNick == Nick)
			Nick = NewNick;
	}
}

void C4Network2IRCClient::OnNumericCommand(const char *szSender, int iCommand, const char *szParameters)
{
	bool fShowMessage = true;
	// Get target
	std::string Target = ircExtractPar(&szParameters);
	// Handle command
	switch (iCommand)
	{

	case 433: // Nickname already in use
	{
		std::string DesiredNick = ircExtractPar(&szParameters);
		// Automatically try to choose a new one
		DesiredNick += '_';
		Send("NICK", DesiredNick.c_str());
		break;
	}

	case 376: // End of MOTD
	case 422: // MOTD missing
		// Let's take this a sign that the connection is established.
		OnConnected();
		break;

	case 331: // No topic set
	case 332: // Topic notify / change
	{
		// Get Channel name and topic
		std::string Channel = ircExtractPar(&szParameters);
		std::string Topic = (iCommand == 332 ? ircExtractPar(&szParameters) : std::string());
		// Set it
		AddChannel(Channel.c_str())->OnTopic(Topic.c_str());
		// Log
		if (!Topic.empty())
			PushMessage(MSG_Status, szSender, Channel.c_str(), FormatString(LoadResStr("IDS_MSG_TOPICIN"), Channel.c_str(), Topic.c_str()).c_str());
	}
	break;

	case 333: // Last topic change
		fShowMessage = false; // ignore
		break;

	case 353: // Names in channel
	{
		// Get Channel name and name list
		std::string Junk = ircExtractPar(&szParameters); // ??!
		std::string Channel = ircExtractPar(&szParameters);
		std::string Names = ircExtractPar(&szParameters);
		// Set it
		AddChannel(Channel.c_str())->OnUsers(Names.c_str(), Prefixes.c_str());
		fShowMessage = false;
	}
	break;

	case 366: // End of names list
	{
		// Get Channel name
		std::string Channel = ircExtractPar(&szParameters);
		// Finish
		AddChannel(Channel.c_str())->OnUsersEnd();
		fShowMessage = false;
		// Notify
		if (pNotify) pNotify->PushEvent(Ev_IRC_Message, this);
	}
	break;

	case 4: // Server version
		fShowMessage = false; // ignore
		break;

	case 5: // Server support string
	{
		while (szParameters && *szParameters)
		{
			// Get support-token.
			std::string Token = ircExtractPar(&szParameters);
			std::string_view Parameter = TextUntil(Token, '=');
			// Check if it's interesting and safe data if so.
			if (EqualsNoCase(Parameter, "PREFIX"))
			{
				size_t iPrefixesPos = Token.find('=');
				Prefixes = iPrefixesPos == std::string::npos ? "" : Token.substr(iPrefixesPos + 1);
			}
		}
		fShowMessage = false;
	}
	break;

	}
	// Show embedded message, if any?
	if (fShowMessage)
	{
		// Check if first parameter is some sort of channel name
		C4Network2IRCChannel *pChannel = nullptr;
		if (szParameters && *szParameters && *szParameters != ':')
			pChannel = getChannel(ircExtractPar(&szParameters).c_str());
		// Go over other parameters
		const char *pMsg = szParameters;
		while (pMsg && *pMsg && *pMsg != ':')
			pMsg = SSearch(pMsg, " ");
		// Show it
		if (pMsg && *pMsg)
		{
			if (!pChannel)
				PushMessage(MSG_Server, szSender, Nick.c_str(), pMsg + 1);
			else
				PushMessage(MSG_Status, szSender, pChannel->getName(), pMsg + 1);
		}
	}
}

void C4Network2IRCClient::OnConnected()
{

	// Set flag
	fConnected = true;

	// Try to join channel(s)
	if (!AutoJoin.empty())
		Join(AutoJoin.c_str());

}

void C4Network2IRCClient::OnMessage(bool fNotice, const char *szSender, const char *szTarget, const char *szText)
{
	// CTCP tagged data?
	const char X_DELIM = '\001';
	if (szText[0] == X_DELIM)
	{
		// Process messages (it's very rarely more than one, but the spec allows it)
		const char *pMsg = szText + 1;
		while (*pMsg)
		{
			// Find end
			const char *pEnd = strchr(pMsg, X_DELIM);
			if (!pEnd) pEnd = pMsg + SLen(pMsg);
			// Copy CTCP query/reply, get tag
			std::string CTCP(pMsg, pEnd - pMsg);
			std::string Tag(TextUntil(CTCP, ' '));
			size_t iDataPos = CTCP.find(' ');
			std::string Data = iDataPos == std::string::npos ? "" : CTCP.substr(iDataPos + 1);
			std::string Sender(TextUntil(szSender ? szSender : "", '!'));
			// Process
			if (EqualsNoCase(Tag, "ACTION"))
				PushMessage(MSG_Action, szSender, szTarget, Data.c_str());
			if (EqualsNoCase(Tag, "FINGER") && !fNotice)
			{
				std::string Answer = LoadResStr("IDS_PRC_UNREGUSER"); //ToDo: Anser sth. else

				Send("NOTICE", FormatString("%s :%cFINGER %s%c",
				                            Sender.c_str(), X_DELIM,
				                            Answer.c_str(),
				                            X_DELIM).c_str());
			}
			if (EqualsNoCase(Tag, "VERSION") && !fNotice)
				Send("NOTICE", FormatString("%s :%cVERSION " C4ENGINECAPTION ":" C4VERSION ":" C4_OS "%c",
				                            Sender.c_str(), X_DELIM, X_DELIM).c_str());
			if (EqualsNoCase(Tag, "PING") && !fNotice)
				Send("NOTICE", FormatString("%s :%cPING %s%c",
				                            Sender.c_str(), X_DELIM, Data.c_str(), X_DELIM).c_str());
			// Get next message
			pMsg = pEnd;
			if (*pMsg == X_DELIM) pMsg++;
		}
	}

	// Standard message (not CTCP tagged): Push
	else
		PushMessage(fNotice ? MSG_Notice : MSG_Message, szSender, szTarget, szText);

}

void C4Network2IRCClient::PopMessage()
{
	if (!iLogLength) return;
	// Unlink message
	C4Network2IRCMessage *pMsg = pLog;
	pLog = pMsg->Next;
	if (!pLog) pLogEnd = nullptr;
	if (pLogLastRead == pMsg) pLogLastRead = nullptr;
	// Delete it
	delete pMsg;
	iLogLength--;
	if (iUnreadLogLength > iLogLength) iUnreadLogLength = iLogLength;
}

void C4Network2IRCClient::PushMessage(C4Network2IRCMessageType eType, const char *szSource, const char *szTarget, const char *szText)
{
	// Create message
	C4Network2IRCMessage *pMsg = new C4Network2IRCMessage(eType, szSource, szTarget, szText);
	// Add to list
	if (pLogEnd)
	{
		pLogEnd->Next = pMsg;
	}
	else
	{
		pLog = pMsg;
	}
	pLogEnd = pMsg;
	// Count
	iLogLength++;
	iUnreadLogLength++;
	while (iLogLength > C4NetIRCMaxLogLength)
		PopMessage();
	// Notify
	if (pNotify)
		pNotify->PushEvent(Ev_IRC_Message, this);
}

C4Network2IRCChannel *C4Network2IRCClient::AddChannel(const char *szName)
{
	// Already exists?
	C4Network2IRCChannel *pChan = getChannel(szName);
	if (pChan) return pChan;
	// Create new, insert
	pChan = new C4Network2IRCChannel(szName);
	pChan->Next = pChannels;
	pChannels = pChan;
	return pChan;
}

void C4Network2IRCClient::DeleteChannel(C4Network2IRCChannel *pChannel)
{
	// Unlink
	if (pChannel == pChannels)
		pChannels = pChannel->Next;
	else
	{
		C4Network2IRCChannel *pPrev = pChannels;
		while (pPrev && pPrev->Next != pChannel)
			pPrev = pPrev->Next;
		if (pPrev)
			pPrev->Next = pChannel->Next;
	}
	// Delete
	delete pChannel;
}
