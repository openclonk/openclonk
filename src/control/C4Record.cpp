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
// scenario record functionality

#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "game/C4Application.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "game/C4Simulation.h"
#include "c4group/C4Language.h"
#include "control/C4Record.h"

#include "control/C4GameControl.h"
#include "control/C4GameSave.h"
#include "control/C4PlayerInfo.h"
#include "editor/C4Console.h"
#include "player/C4Player.h"
#include "lib/C4Random.h"
#include "script/C4AulExec.h"

#define IMMEDIATEREC

CStdFile DbgRecFile;

void AddDbgRec(C4RecordChunkType eType, const void *pData, int iSize)
{
	if (C4Game::HasActive()) C4Game::Active().Simulation.Trace(eType, pData, iSize);
}

void ConfigureDebugRecording(C4AulExec &exec, C4Simulation &simulation, C4GameControl &control, bool enabled)
{
	// Detach producers before releasing the receiver during shutdown.
	exec.traceCall = nullptr;
	exec.traceDirectExec = nullptr;
	simulation.RandomStream.SetRecorder(nullptr);
	simulation.Trace.SetReceiver(nullptr);
	if (!enabled) return;

	simulation.Trace.SetReceiver([&control](C4RecordChunkType type, const void *data, int size)
	{
		control.DbgRec(type, static_cast<const uint8_t *>(data), size);
	});
	simulation.RandomStream.SetRecorder([&simulation](int count, uint32_t range, uint32_t value)
	{
		const C4RCRandom rc{count, range, value};
		simulation.Trace(RCT_Random, &rc, sizeof(rc));
	});
	if (DEBUGREC_SCRIPT)
	{
		exec.traceCall = [&simulation](const std::string &call)
		{
			simulation.Trace(RCT_AulFunc, call.c_str(), static_cast<int>(call.size() + 1));
		};
		exec.traceDirectExec = [&simulation](const char *script, int32_t number)
		{
			simulation.Trace(RCT_DirectExec, script, static_cast<int>(strlen(script) + 1));
			simulation.Trace(RCT_DirectExec, &number, sizeof(number));
		};
	}
}

void C4PktDebugRec::CompileFunc(StdCompiler *pComp)
{
	// type
	pComp->Value(mkNamingAdapt(mkIntAdapt(eType), "Type"));
	// Packet data
	C4PktBuf::CompileFunc(pComp);
}

C4RecordChunk::C4RecordChunk()
		: pCtrl(nullptr)
{

}

void C4RecordChunk::Delete()
{
	switch (Type)
	{
	case RCT_Ctrl: delete pCtrl; pCtrl = nullptr; break;
	case RCT_CtrlPkt: delete pPkt; pPkt = nullptr; break;
	case RCT_End: break;
	case RCT_Frame: break;
	case RCT_File: delete pFileData; break;
	default: delete pDbg; pDbg = nullptr; break;
	}
}

void C4RecordChunk::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkNamingAdapt(Frame, "Frame"));
	pComp->Value(mkNamingAdapt(mkIntAdapt(Type), "Type"));
	switch (Type)
	{
	case RCT_Ctrl: pComp->Value(mkPtrAdaptNoNull(pCtrl)); break;
	case RCT_CtrlPkt: pComp->Value(mkPtrAdaptNoNull(pPkt)); break;
	case RCT_End: break;
	case RCT_Frame: break;
	case RCT_File: pComp->Value(Filename); pComp->Value(mkPtrAdaptNoNull(pFileData)); break;
	default: pComp->Value(mkPtrAdaptNoNull(pDbg)); break;
	}
}

C4Record::C4Record() = default;

C4Record::~C4Record() = default;

bool C4Record::Start(bool fInitial)
{
	// no double record
	if (fRecording) return false;

	// create demos folder
	if (!C4Config::Active().General.CreateSaveFolder(C4Config::Active().AtUserDataPath(C4CFN_Records), LoadResStr("IDS_GAME_RECORDSTITLE")))
		return false;

	// various infos
	std::string sScenName(GetFilenameOnly(C4Game::Active().Parameters.Scenario.getFile()));

	// remove trailing numbers from scenario name (e.g. from savegames) - could we perhaps use C4S.Head.Origin instead...?
	size_t iScenNameLen = sScenName.size();
	while (iScenNameLen > 1 && Inside<char>(sScenName[iScenNameLen - 1], '0', '9'))
		--iScenNameLen;
	sScenName.resize(iScenNameLen);

	// determine index (by total number of records)
	Index = 1;
	for (DirectoryIterator i(C4Config::Active().AtUserDataPath(C4CFN_Records)); *i; ++i)
		if (WildcardMatch(C4CFN_ScenarioFiles, *i))
			Index++;

	// compose record filename
	sFilename = FormatString("%s" DirSep "%03i-%s.ocs", C4Config::Active().AtUserDataPath(C4CFN_Records), Index, sScenName.c_str());

	// log
	std::string sLog = FormatString(LoadResStr("IDS_PRC_RECORDINGTO"), sFilename.c_str());
	if (C4Game::Active().Clock.FrameCounter) sLog += FormatString(" (Frame %d)", C4Game::Active().Clock.FrameCounter);
	Log(sLog.c_str());

	// save game - this also saves player info list
	C4GameSaveRecord saveRec(fInitial, Index, C4Game::Active().Parameters.isLeague());
	if (!saveRec.Save(sFilename.c_str())) return false;
	saveRec.Close();

	// unpack group, if neccessary
	if ( !DirectoryExists(sFilename.c_str()) &&
	     !C4Group_UnpackDirectory(sFilename.c_str()) )
		return false;

	// open control record file
	std::string szCtrlRecFilename = FormatString("%s" DirSep C4CFN_CtrlRec, sFilename.c_str());
	if (!CtrlRec.Create(szCtrlRecFilename.c_str())) return false;

	// open log file in record
	std::string szLogRecFilename = FormatString("%s" DirSep C4CFN_LogRec, sFilename.c_str());
	if (!LogRec.Create(szLogRecFilename.c_str())) return false;

	// open record group
	if (!RecordGrp.Open(sFilename.c_str()))
		return false;

	// record go
	fStreaming = false;
	fRecording = true;
	iLastFrame = 0;
	return true;
}

bool C4Record::Stop(std::string *pRecordName, uint8_t *pRecordSHA1)
{
	// safety
	if (!fRecording) return false;
	if (!DirectoryExists(sFilename.c_str())) return false;

	// streaming finished
	StopStreaming();

	// save desc into record group
	C4GameSaveRecord saveRec(false, Index, C4Game::Active().Parameters.isLeague());
	saveRec.SaveDesc(RecordGrp);

	// save end player infos into record group
	C4Game::Active().PlayerInfos.Save(RecordGrp, C4CFN_RecPlayerInfos);
	RecordGrp.Close();

	// write last entry and close
	C4RecordChunkHead Head;
	Head.iFrm = 37;
	Head.Type = RCT_End;
	CtrlRec.Write(&Head, sizeof(Head));
	CtrlRec.Close();

	LogRec.Close();

	// pack group
	if (!C4Config::Active().General.DebugRec)
		if (!C4Group_PackDirectory(sFilename.c_str())) return false;

	// return record data
	if (pRecordName)
		*pRecordName = sFilename;
	if (pRecordSHA1)
		if (!GetFileSHA1(sFilename.c_str(), pRecordSHA1))
			return false;

	// ok
	fRecording = false;
	return true;
}

bool C4Record::Rec(const C4Control &Ctrl, int iFrame)
{
	if (!fRecording) return false;
	// don't record empty control
	if (!Ctrl.firstPkt()) return true;
	// create copy
	C4Control Cpy; Cpy.Copy(Ctrl);
	// prepare it for record
	Cpy.PreRec(this);
	// record it
	return Rec(iFrame, DecompileToBuf<StdCompilerBinWrite>(Cpy), RCT_Ctrl);
}

bool C4Record::Rec(C4PacketType eCtrlType, C4ControlPacket *pCtrl, int iFrame)
{
	if (!fRecording) return false;
	// create copy
	C4IDPacket Pkt = C4IDPacket(eCtrlType, pCtrl, false); if (!Pkt.getPkt()) return false;
	C4ControlPacket *pCtrlCpy = static_cast<C4ControlPacket *>(Pkt.getPkt());
	// prepare for recording
	pCtrlCpy->PreRec(this);
	// record it
	return Rec(iFrame, DecompileToBuf<StdCompilerBinWrite>(Pkt), RCT_CtrlPkt);
}

bool C4Record::Rec(int iFrame, const StdBuf &sBuf, C4RecordChunkType eType)
{
	// filler chunks (this should never be necessary, though)
	while (iFrame > int(iLastFrame + 0xff))
		Rec(iLastFrame + 0xff, StdBuf(), RCT_Frame);
	// get frame difference
	uint8_t iFrameDiff = std::max<uint8_t>(0, iFrame - iLastFrame);
	iLastFrame += iFrameDiff;
	// create head
	C4RecordChunkHead Head = { iFrameDiff, uint8_t(eType) };
	// pack
	CtrlRec.Write(&Head, sizeof(Head));
	CtrlRec.Write(sBuf.getData(), sBuf.getSize());
#ifdef IMMEDIATEREC
	// immediate rec: always flush
	CtrlRec.Flush();
#endif
	// Stream
	if (fStreaming)
		Stream(Head, sBuf);
	return true;
}

void C4Record::Stream(const C4RecordChunkHead &Head, const StdBuf &sBuf)
{
	if (!fStreaming) return;
	StreamingData.Append(&Head, sizeof(Head));
	StreamingData.Append(sBuf.getData(), sBuf.getSize());
}

bool C4Record::AddFile(const char *szLocalFilename, const char *szAddAs, bool fDelete)
{
	if (!fRecording) return false;

	// Streaming?
	if (fStreaming)
	{

		// Special stripping for streaming
		std::string szFile(szLocalFilename);
		if (SEqualNoCase(GetExtension(szAddAs), "ocp"))
		{
			// Create a copy
			std::string szTempFile = szFile;
			MakeTempFilename(&szTempFile);
			szFile = szTempFile;
			if (!CopyItem(szLocalFilename, szFile.c_str()))
				return false;
			// Strip it
			if (!C4Player::Strip(szFile.c_str(), true, C4Game::Active().Definitions))
				return false;
		}

		// Add to stream
		if (!StreamFile(szFile.c_str(), szAddAs))
			return false;

		// Remove temporary file
		if (szFile != szLocalFilename)
			EraseItem(szFile.c_str());
	}

	// Add to record group
	if (fDelete)
	{
		if (!RecordGrp.Move(szLocalFilename, szAddAs))
			return false;
	}
	else
	{
		if (!RecordGrp.Add(szLocalFilename, szAddAs))
			return false;
	}

	return true;
}

bool C4Record::StartStreaming(bool fInitial)
{
	if (!fRecording) return false;
	if (fStreaming) return false;

	// Get temporary file name
	std::string sTempFilename = sFilename;
	MakeTempFilename(&sTempFilename);

	// Save start state (without copy of scenario!)
	C4GameSaveRecord saveRec(fInitial, Index, C4Game::Active().Parameters.isLeague(), false);
	if (!saveRec.Save(sTempFilename.c_str())) return false;
	saveRec.Close();

	// Add file into stream, delete file
	fStreaming = true;
	if (!StreamFile(sTempFilename.c_str(), sFilename.c_str()))
	{
		fStreaming = false;
		return false;
	}

	// Okay
	EraseFile(sTempFilename.c_str());
	iStreamingPos = 0;
	return true;
}

void C4Record::ClearStreamingBuf(unsigned int iAmount)
{
	iStreamingPos += iAmount;
	if (iAmount == StreamingData.getSize())
		StreamingData.Clear();
	else
	{
		StreamingData.Move(iAmount, StreamingData.getSize() - iAmount);
		StreamingData.SetSize(StreamingData.getSize() - iAmount);
	}
}

void C4Record::StopStreaming()
{
	fStreaming = false;
}

bool C4Record::StreamFile(const char *szLocalFilename, const char *szAddAs)
{

	// Load file into memory
	StdBuf FileData;
	if (!FileData.LoadFromFile(szLocalFilename))
		return false;

	// Prepend name
	StdBuf Packed = DecompileToBuf<StdCompilerBinWrite>(
	                  mkInsertAdapt(std::string(szAddAs), FileData, false));

	// Add to stream
	C4RecordChunkHead Head = { 0, RCT_File };
	Stream(Head, Packed);
	return true;
}

// set defaults
C4Playback::C4Playback() = default;

C4Playback::~C4Playback()
{
	Clear();
}

bool C4Playback::Open(C4Group &rGrp)
{
	// clean up
	Clear();
	iLastSequentialFrame = 0;
	bool fStrip = false;

	// open group? Then do some sequential reading for large files
	// Can't do this when a dump is forced, because the dump needs all data
	// Also can't do this when stripping is desired
	fLoadSequential = !rGrp.IsPacked() && C4Game::Active().RecordDumpFile.empty() && !fStrip;

	// get text record file
	if (std::optional<std::string> TextBuf = rGrp.LoadEntryString(C4CFN_CtrlRecText))
	{
		if (!ReadText(*TextBuf))
			return false;
	}
	else
	{
		// get record file
		if (fLoadSequential)
		{
			if (!rGrp.FindEntry(C4CFN_CtrlRec)) return false;
			if (!playbackFile.Open(FormatString("%s%c%s", rGrp.GetFullName().c_str(), (char) DirectorySeparator, (const char *) C4CFN_CtrlRec).c_str())) return false;
			// forcing first chunk to be read; will call ReadBinary
			currChunk = chunks.end();
			if (!NextSequentialChunk())
			{
				// empty replay??!
				LogFatal("Record: Binary read error.");
				return false;
			}
		}
		else
		{
			// non-sequential reading: Just read as a whole
			StdBuf BinaryBuf;
			if (rGrp.LoadEntry(C4CFN_CtrlRec, &BinaryBuf))
			{
				if (!ReadBinary(BinaryBuf))
					return false;
			}
			else
			{
				// file too large? Try sequential loading and parsing
				/*        size_t iSize;
				        if (rGrp.AccessEntry(C4CFN_CtrlRec, &iSize))
				          {
				          CStdFile fOut; fOut.Create(Game.RecordDumpFile.c_str());
				          fLoadSequential = true;
				          const size_t iChunkSize = 1024*1024*16; // 16M
				          while (iSize)
				            {
				            size_t iLoadSize = std::min<size_t>(iChunkSize, iSize);
				            BinaryBuf.SetSize(iLoadSize);
				            if (!rGrp.Read(BinaryBuf.getMData(), iLoadSize))
				              {
				              LogFatal("Record: Binary load error!");
				              return false;
				              }
				            iSize -= iLoadSize;
				            if (!ReadBinary(BinaryBuf)) return false;
				            LogF("%d binary remaining", iSize);
				            currChunk = chunks.begin();
				            if (fStrip) Strip();
				            std::string s = ReWriteText();
				            fOut.WriteString(s.c_str());
				            LogF("Wrote %d text bytes (%d binary remaining)", (int) s.size(), iSize);
				            chunks.clear();
				            }
				          fOut.Close();
				          fLoadSequential = false;
				          }
				        else*/
				{
					// no control data?
					LogFatal("Record: No control data found!");
					return false;
				}
			}
		}
	}
	// rewrite record
	if (fStrip) Strip();
	if (!C4Game::Active().RecordDumpFile.empty())
	{
		if (SEqualNoCase(GetExtension(C4Game::Active().RecordDumpFile.c_str()), "txt"))
			SaveStringToFile(C4Game::Active().RecordDumpFile.c_str(), ReWriteText());
		else
			ReWriteBinary().SaveToFile(C4Game::Active().RecordDumpFile.c_str());
	}
	// reset status
	currChunk = chunks.begin();
	Finished = false;
	// external debugrec file
	if (!C4Config::Active().General.DebugRecExternalFile.empty() && C4Config::Active().General.DebugRec)
	{
		if (C4Config::Active().General.DebugRecWrite)
		{
			if (!DbgRecFile.Create(C4Config::Active().General.DebugRecExternalFile.c_str()))
			{
				LogFatal(FormatString(R"(DbgRec: Creation of external file "%s" failed!)", C4Config::Active().General.DebugRecExternalFile.c_str()).c_str());
				return false;
			}
			else LogF(R"(DbgRec: Writing to "%s"...)", C4Config::Active().General.DebugRecExternalFile.c_str());
		}
		else
		{
			if (!DbgRecFile.Open(C4Config::Active().General.DebugRecExternalFile.c_str()))
			{
				LogFatal(FormatString(R"(DbgRec: Opening of external file "%s" failed!)", C4Config::Active().General.DebugRecExternalFile.c_str()).c_str());
				return false;
			}
			else LogF(R"(DbgRec: Checking against "%s"...)", C4Config::Active().General.DebugRecExternalFile.c_str());
		}
	}
	// ok
	return true;
}

bool C4Playback::ReadBinary(const StdBuf &Buf)
{
	// sequential reading: Take over rest from last buffer
	const StdBuf *pUseBuf; uint32_t iFrame = 0;
	if (fLoadSequential)
	{
		sequentialBuffer.Append(Buf);
		pUseBuf = &sequentialBuffer;
		iFrame = iLastSequentialFrame;
	}
	else
		pUseBuf = &Buf;
	// get buffer data
	size_t iPos = 0; bool fFinished = false;
	do
	{
		// unpack header
		if (pUseBuf->getSize() - iPos < sizeof(C4RecordChunkHead)) break;
		const C4RecordChunkHead *pHead = getBufPtr<C4RecordChunkHead>(*pUseBuf, iPos);
		// get chunk
		iPos += sizeof(C4RecordChunkHead);
		StdBuf Chunk = pUseBuf->getPart(iPos, pUseBuf->getSize() - iPos);
		// Create entry
		C4RecordChunk c;
		c.Frame = (iFrame + pHead->iFrm);
		c.Type = pHead->Type;
		// Unpack data
		try
		{
			// Initialize compiler
			StdCompilerBinRead Compiler;
			Compiler.setInput(Chunk.getRef());
			Compiler.Begin();
			// Read chunk
			switch (pHead->Type)
			{
			case RCT_Ctrl:
				Compiler.Value(mkPtrAdaptNoNull(c.pCtrl));
				break;
			case RCT_CtrlPkt:
				Compiler.Value(mkPtrAdaptNoNull(c.pPkt));
				break;
			case RCT_End:
				fFinished = true;
				break;
			case RCT_File:
				Compiler.Value(c.Filename);
				Compiler.Value(mkPtrAdaptNoNull(c.pFileData));
				break;
			default:
				// debugrec
				if (pHead->Type >= 0x80)
					Compiler.Value(mkPtrAdaptNoNull(c.pDbg));
			}
			// Advance over data
			Compiler.End();
			iPos += Compiler.getPosition();
		}
		catch (const StdCompiler::EOFException &pEx)
		{
			// This is to be expected for sequential reading
			if (fLoadSequential)
			{
				iPos -= sizeof(C4RecordChunkHead);
				break;
			}
			LogF("Record: Binary unpack error: %s", pEx.Msg.c_str());
			c.Delete();
			return false;
		}
		catch (const StdCompiler::Exception &pEx)
		{
			LogF("Record: Binary unpack error: %s", pEx.Msg.c_str());
			c.Delete();
			return false;
		}
		// Add to list
		chunks.push_back(c); c.pPkt = nullptr;
		iFrame = c.Frame;
	}
	while (!fFinished);
	// erase everything but the trailing part from sequential buffer
	if (fLoadSequential)
	{
		if (iPos >= sequentialBuffer.getSize())
			sequentialBuffer.Clear();
		else if (iPos)
		{
			sequentialBuffer.Move(iPos, sequentialBuffer.getSize() - iPos);
			sequentialBuffer.Shrink(iPos);
		}
		// remember frame
		iLastSequentialFrame = iFrame;
	}
	return true;
}

bool C4Playback::ReadText(const std::string &Buf)
{
	return CompileFromBuf_LogWarn<StdCompilerINIRead>(mkNamingAdapt(mkSTLContainerAdapt(chunks), "Rec"), Buf, C4CFN_CtrlRecText);
}

void C4Playback::NextChunk()
{
	assert(currChunk != chunks.end());
	++currChunk;
	if (currChunk != chunks.end()) return;
	// end of all chunks if not loading sequential here
	if (!fLoadSequential) return;
	// otherwise, get next few chunks
	for (auto & chunk : chunks) chunk.Delete();
	chunks.clear(); currChunk = chunks.end();
	NextSequentialChunk();
}

bool C4Playback::NextSequentialChunk()
{
	StdBuf BinaryBuf; size_t iRealSize;
	BinaryBuf.New(4096);
	// load data until a chunk could be filled
	for (;;)
	{
		iRealSize = 0;
		playbackFile.Read(BinaryBuf.getMData(), 4096, &iRealSize);
		if (!iRealSize) return false;
		BinaryBuf.SetSize(iRealSize);
		if (!ReadBinary(BinaryBuf)) return false;
		// okay, at least one chunk has been read!
		if (chunks.size())
		{
			currChunk = chunks.begin();
			return true;
		}
	}
	// playback file reading failed - looks like we're done
	return false;
}

std::string C4Playback::ReWriteText()
{
	// Would work, too, but is currently too slow due to bad buffering inside StdCompilerINIWrite:
	// return DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(mkSTLContainerAdapt(chunks), "Rec"));
	std::string Output;
	for (chunks_t::const_iterator i = chunks.begin(); i != chunks.end(); i++)
	{
		Output += std::string_view(DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(mkDecompileAdapt(*i), "Rec")));
		Output += "\n\n";
	}
	return Output;
}

StdBuf C4Playback::ReWriteBinary()
{
	const int OUTPUT_GROW = 16 * 1024;
	StdBuf Output; int iPos = 0;
	bool fFinished = false;
	int32_t iFrame = 0;
	for (chunks_t::const_iterator i = chunks.begin(); !fFinished && i != chunks.end(); i++)
	{
		// Check frame difference
		if (i->Frame - iFrame < 0 || i->Frame - iFrame > 0xff)
			LogF("ERROR: Invalid frame difference between chunks (0-255 allowed)! Data will be invalid!");
		// Pack data
		StdBuf Chunk;
		try
		{
			switch (i->Type)
			{
			case RCT_Ctrl:
				Chunk = DecompileToBuf<StdCompilerBinWrite>(*i->pCtrl);
				break;
			case RCT_CtrlPkt:
				Chunk = DecompileToBuf<StdCompilerBinWrite>(*i->pPkt);
				break;
			case RCT_End:
				fFinished = true;
				break;
			default: // debugrec
				if (i->pDbg)
					Chunk = DecompileToBuf<StdCompilerBinWrite>(*i->pDbg);
				break;
			}
		}
		catch (const StdCompiler::Exception &pEx)
		{
			LogF("Record: Binary unpack error: %s", pEx.Msg.c_str());
			return StdBuf();
		}
		// Grow output
		while (Output.getSize() - iPos < sizeof(C4RecordChunkHead) + Chunk.getSize())
			Output.Grow(OUTPUT_GROW);
		// Write header
		C4RecordChunkHead *pHead = getMBufPtr<C4RecordChunkHead>(Output, iPos);
		pHead->Type = i->Type;
		pHead->iFrm = i->Frame - iFrame;
		iPos += sizeof(C4RecordChunkHead);
		iFrame = i->Frame;
		// Write chunk
		Output.Write(Chunk, iPos);
		iPos += Chunk.getSize();
	}
	Output.SetSize(iPos);
	return Output;
}

void C4Playback::Strip()
{
	// Strip what?
	const bool fStripPlayers = false;
	const bool fStripSyncChecks = false;
	const bool fStripDebugRec = true;
	const bool fCheckCheat = false;
	const bool fStripMessages = true;
	const int32_t iEndFrame = -1;
	// Iterate over chunk list
	for (chunks_t::iterator i = chunks.begin(); i != chunks.end(); )
	{
		// Strip rest of record?
		if (iEndFrame >= 0 && i->Frame > iEndFrame)
		{
			// Remove this and all remaining chunks
			while (i != chunks.end())
			{
				i->Delete();
				i = chunks.erase(i);
			}
			// Push new End-Chunk
			C4RecordChunk EndChunk;
			EndChunk.Frame = iEndFrame;
			EndChunk.Type = RCT_End;
			chunks.push_back(EndChunk);
			// Done
			break;
		}
		switch (i->Type)
		{
		case RCT_Ctrl:
		{
			// Iterate over controls
			C4Control *pCtrl = i->pCtrl;
			for (C4IDPacket *pPkt = pCtrl->firstPkt(), *pNext; pPkt; pPkt = pNext)
			{
				pNext = pCtrl->nextPkt(pPkt);
				switch (pPkt->getPktType())
				{
					// Player join: Strip player file (if possible)
				case CID_JoinPlr:
					if (fStripPlayers)
					{
						C4ControlJoinPlayer *pJoinPlr = static_cast<C4ControlJoinPlayer *>(pPkt->getPkt());
						pJoinPlr->Strip();
					}
					break;
					// EM commands: May be cheats, so log them
				case CID_Script:
				case CID_EMMoveObj:
				case CID_EMDrawTool:
				case CID_ReInitScenario:
				case CID_EditGraph:
					if (fCheckCheat) Log(DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(*pPkt, FormatString("Frame %d", i->Frame).c_str())).c_str());
					break;
					// Strip sync check
				case CID_SyncCheck:
					if (fStripSyncChecks)
					{
						i->pCtrl->Delete(pPkt);
					}
					break;
				default:
					// TODO
					break;
				}
			}
			// Strip empty control lists (always)
			if (!pCtrl->firstPkt())
			{
				i->Delete();
				i = chunks.erase(i);
			}
			else
				i++;
		}
		break;
		case RCT_CtrlPkt:
		{
			bool fStripThis=false;
			switch (i->pPkt->getPktType())
			{
				// EM commands: May be cheats, so log them
			case CID_Script:
			case CID_EMMoveObj:
			case CID_EMDrawTool:
			case CID_ReInitScenario:
			case CID_EditGraph:
				if (fCheckCheat) Log(DecompileToBuf<StdCompilerINIWrite>(mkNamingAdapt(*i->pPkt, FormatString("Frame %d", i->Frame).c_str())).c_str());
				break;
				// Strip some stuff
			case CID_SyncCheck:
				if (fStripSyncChecks) fStripThis = true;
				break;
			case CID_Message:
				if (fStripMessages) fStripThis=true;
				break;
			default:
				// TODO
				break;
			}
			if (fStripThis)
			{
				i->Delete();
				i = chunks.erase(i);
			}
			else i++;
		}
		break;
		case RCT_End:
			i++;
			break;
		default:
			// Strip debugrec
			if (fStripDebugRec)
			{
				i->Delete();
				i = chunks.erase(i);
			}
			else
				i++;
		}
	}
}


bool C4Playback::ExecuteControl(C4Control *pCtrl, int iFrame)
{
	// still playbacking?
	if (currChunk == chunks.end()) return false;
	if (Finished) { Finish(); return false; }
	if (C4Config::Active().General.DebugRec)
	{
		if (DebugRec.firstPkt())
			DebugRecError("Debug rec overflow!");
		DebugRec.Clear();
	}
	// return all control until this frame
	while (currChunk != chunks.end() && currChunk->Frame <= iFrame)
	{
		switch (currChunk->Type)
		{
		case RCT_Ctrl:
			pCtrl->Append(*currChunk->pCtrl);
			break;

		case RCT_CtrlPkt:
		{
			C4IDPacket Packet(*currChunk->pPkt);
			pCtrl->Add(Packet.getPktType(), std::unique_ptr<C4ControlPacket>(static_cast<C4ControlPacket *>(Packet.getPkt())));
			Packet.Default();
			break;
		}

		case RCT_End:
			// end of playback; stop it!
			Finished=true;
			break;

		default: // expect it to be debug rec
			if (C4Config::Active().General.DebugRec)
			{
				// append to debug rec buffer
				if (currChunk->pDbg)
				{
					DebugRec.Add(CID_DebugRec, std::unique_ptr<C4PacketBase>(currChunk->pDbg));
					// the debugrec buffer is now responsible for deleting the packet
					currChunk->pDbg = nullptr;
				}
				break;
			}
		}
		// next chunk
		NextChunk();
	}
	return true;
}

void C4Playback::Finish()
{
	Clear();
	// finished playback: end game
	if (C4Application::Instance().Console.Active)
	{
		++C4Game::Active().HaltCount;
		C4Application::Instance().Console.UpdateHaltCtrls(!!C4Game::Active().HaltCount);
	}
	else
	{
		C4Game::Active().DoGameOver();
	}
	// finish playback: enable controls
	C4Application::Instance().Control.ChangeToLocal();
}

void C4Playback::Clear()
{
	// free stuff
	for (auto & chunk : chunks) chunk.Delete();
	chunks.clear(); currChunk = chunks.end();
	playbackFile.Close();
	sequentialBuffer.Clear();
	fLoadSequential = false;
	if (C4Config::Active().General.DebugRec)
	{
		C4IDPacket *pkt;
		while ((pkt = DebugRec.firstPkt())) DebugRec.Delete(pkt);
		if (!C4Config::Active().General.DebugRecExternalFile.empty())
			DbgRecFile.Close();
	}
	// done
	Finished = true;
}

const char * GetRecordChunkTypeName(C4RecordChunkType eType)
{
	switch (eType)
	{
	case RCT_Ctrl: return "Ctrl";  // control
	case RCT_CtrlPkt: return "CtrlPkt";  // control packet
	case RCT_Frame: return "Frame";  // beginning frame
	case RCT_End: return "End"; // --- the end ---
	case RCT_Log: return "Log";  // log message
	case RCT_File: return "File"; // file data
		// DEBUGREC
	case RCT_Block: return "Block";  // point in Game::Execute
	case RCT_SetPix: return "SetPix";  // set landscape pixel
	case RCT_ExecObj: return "ExecObj";  // exec object
	case RCT_Random: return "Random";  // Random()-call
	case RCT_Rn3: return "Rn3";  // Rn3()-call
	case RCT_MMC: return "MMC";  // create MassMover
	case RCT_MMD: return "MMD";  // destroy MassMover
	case RCT_CrObj: return "CrObj";  // create object
	case RCT_DsObj: return "DsObj";  // remove object
	case RCT_GetPix: return "GetPix";  // get landscape pixel; let the Gigas flow!
	case RCT_RotVtx1: return "RotVtx1";  // before shape is rotated
	case RCT_RotVtx2: return "RotVtx2";  // after shape is rotated
	case RCT_ExecPXS: return "ExecPXS";  // execute pxs system
	case RCT_Sin: return "Sin";  // sin by Shape-Rotation
	case RCT_Cos: return "Cos";  // cos by Shape-Rotation
	case RCT_Map: return "Map";  // map dump
	case RCT_Ls: return "Ls";  // complete landscape dump!
	case RCT_MCT1: return "MCT1";  // MapCreatorS2: before transformation
	case RCT_MCT2: return "MCT2";  // MapCreatorS2: after transformation
	case RCT_AulFunc: return "AulFunc";  // script function call
	case RCT_ObjCom: return "ObjCom";  // object com
	case RCT_PlrCom: return "PlrCom";  // player com
	case RCT_PlrInCom: return "PlrInCom";  // player InCom
	case RCT_MatScan: return "MatScan";  // landscape scan execute
	case RCT_MatScanDo: return "MatScanDo";  // landscape scan mat change
	case RCT_Area: return "Area";  // object area change
	case RCT_MenuAdd: return "MenuAdd";  // add menu item
	case RCT_MenuAddC: return "MenuAddC";  // add menu item: Following commands
	case RCT_OCF: return "OCF";  // OCF setting of updating
	case RCT_DirectExec: return "DirectExec";  // a DirectExec-script
	case RCT_Definition: return "Definition";  // Definition callback

	case RCT_Custom: return "Custom"; // varies

case RCT_Undefined: default: return "Undefined";
	};
}

std::string GetDbgRecPktData(C4RecordChunkType eType, const StdBuf & RawData)
{
	std::string r;
	switch (eType)
	{
	case RCT_AulFunc: r.assign(reinterpret_cast<const char*>(RawData.getData()), RawData.getSize()-1);
		break;
	default:
		for (unsigned int i=0; i<RawData.getSize(); ++i)
			r += FormatString("%02x ", (uint32_t) *getBufPtr<uint8_t>(RawData, i));
		break;
	}
	return r;
}

void C4Playback::Check(C4RecordChunkType eType, const uint8_t *pData, int iSize)
{
	if (C4Game::Active().Clock.FrameCounter < DEBUGREC_START_FRAME) return;

	C4PktDebugRec PktInReplay;
	bool fHasPacketFromHead = false;
	if (!C4Config::Active().General.DebugRecExternalFile.empty())
	{
		if (C4Config::Active().General.DebugRecWrite)
		{
			// writing of external debugrec file
			DbgRecFile.Write(&eType, sizeof eType);
			int32_t iSize32 = iSize;
			DbgRecFile.Write(&iSize32, sizeof iSize32);
			DbgRecFile.Write(pData, iSize);
			return;
		}
		else
		{
			int32_t iSize32 = 0;
			C4RecordChunkType eTypeRec = RCT_Undefined;
			DbgRecFile.Read(&eTypeRec, sizeof eTypeRec);
			DbgRecFile.Read(&iSize32, sizeof iSize32);
			if (iSize32)
			{
				StdBuf buf;
				buf.SetSize(iSize32);
				DbgRecFile.Read(buf.getMData(), iSize32);
				PktInReplay = C4PktDebugRec(eTypeRec, buf);
			}
		}
	}
	else
	{
		// check debug rec in list
		C4IDPacket *pkt;
		if ((pkt = DebugRec.firstPkt()))
		{
			// copy from list
			PktInReplay = *static_cast<C4PktDebugRec *>(pkt->getPkt());
			DebugRec.Delete(pkt);
		}
		else
		{
			// special sync check skip...
			while (currChunk != chunks.end() && currChunk->Type == RCT_CtrlPkt)
			{
				C4IDPacket Packet(*currChunk->pPkt);
				C4ControlPacket *pCtrlPck = static_cast<C4ControlPacket *>(Packet.getPkt());
				assert(!pCtrlPck->Sync());
				C4Application::Instance().Control.ExecControlPacket(Packet.getPktType(), pCtrlPck);
				NextChunk();
			}
			// record end?
			if (currChunk == chunks.end() || currChunk->Type == RCT_End || Finished)
			{
				Log("DebugRec end: All in sync!");
				C4Game::Active().Simulation.Trace.Finish();
				return;
			}
			// unpack directly from head
			if (currChunk->Type != eType)
			{
				DebugRecError(FormatString("Playback type %x, this type %x", currChunk->Type, eType).c_str());
				return;
			}
			if (currChunk->pDbg)
				PktInReplay = *currChunk->pDbg;

			fHasPacketFromHead = true;
		}
	}
	// record end?
	if (PktInReplay.getType() == RCT_End)
	{
		Log("DebugRec end: All in sync (2)!");
		C4Game::Active().Simulation.Trace.Finish();
		return;
	}
	// replay packet is unpacked to PktInReplay now; check it
	if (PktInReplay.getType() != eType)
	{
		DebugRecError(FormatString("Type %s != %s", GetRecordChunkTypeName(PktInReplay.getType()), GetRecordChunkTypeName(eType)).c_str());
		return;
	}
	if (PktInReplay.getSize() != unsigned(iSize))
	{
		DebugRecError(FormatString("Size %d != %d", (int) PktInReplay.getSize(), (int) iSize).c_str());
	}
	// check packet data
	if (memcmp(PktInReplay.getData(), pData, iSize))
	{
		std::string sErr = FormatString("DbgRecPkt Type %s, size %d", GetRecordChunkTypeName(eType), iSize);
		sErr += " Replay: ";
		StdBuf replay(PktInReplay.getData(), PktInReplay.getSize());
		sErr += GetDbgRecPktData(eType, replay);
		sErr += " Here: ";
		StdBuf here(pData, iSize);
		sErr += GetDbgRecPktData(eType, here);
		DebugRecError(sErr.c_str());
	}
	// packet is fine, jump over it
	if (fHasPacketFromHead)
		NextChunk();
}

void C4Playback::DebugRecError(const char *szError)
{
	LogF("Playback error: %s", szError);
	BREAKPOINT_HERE;
}

std::optional<std::string> C4Playback::StreamToRecord(const char *szStream)
{

	// Load data
	StdBuf CompressedData;
	Log("Reading stream...");
	if (!CompressedData.LoadFromFile(szStream))
		return std::nullopt;

	// Decompress
	unsigned long iStreamSize = CompressedData.getSize() * 5;
	StdBuf StreamData; StreamData.New(iStreamSize);
	while (true)
	{

		// Initialize stream
		z_stream strm;
		ZeroMem(&strm, sizeof strm);
		strm.next_in = getMBufPtr<uint8_t>(CompressedData);
		strm.avail_in = CompressedData.getSize();
		strm.next_out = getMBufPtr<uint8_t>(StreamData);
		strm.avail_out = StreamData.getSize();

		// Decompress
		if (inflateInit(&strm) != Z_OK)
			return std::nullopt;
		int ret = inflate(&strm, Z_FINISH);
		if (ret == Z_OK)
		{
			inflateEnd(&strm);
			break;
		}
		if (ret != Z_BUF_ERROR)
			return std::nullopt;

		// All input consumed?
		iStreamSize = strm.total_out;
		if (strm.avail_in == 0)
		{
			Log("Stream data incomplete, using as much data as possible");
			break;
		}

		// Larger buffer needed
		StreamData.Grow(CompressedData.getSize());
		iStreamSize = StreamData.getSize();
	}
	StreamData.SetSize(iStreamSize);

	// Parse
	C4Playback Playback;
	Playback.ReadBinary(StreamData);
	LogF("Got %lu chunks from stream", static_cast<unsigned long>(Playback.chunks.size()));

	// Get first chunk, which must contain the initial
	chunks_t::iterator chunkIter = Playback.chunks.begin();
	if (chunkIter == Playback.chunks.end() || chunkIter->Type != RCT_File)
		return std::nullopt;

	// Get initial chunk, go over file name
	StdBuf InitialData = *chunkIter->pFileData;

	// Put to temporary file and unpack
	std::string szInitial = "~initial.tmp";
	MakeTempFilename(&szInitial);
	if (!InitialData.SaveToFile(szInitial.c_str()) ||
	    !C4Group_UnpackDirectory(szInitial.c_str()))
		return std::nullopt;

	// Load Scenario.txt from Initial
	C4Group Grp; C4Scenario Initial;
	if (!Grp.Open(szInitial.c_str()) ||
	    !Initial.Load(Grp) ||
	    !Grp.Close())
		return std::nullopt;

	// Copy original scenario
	const char *szOrigin = Initial.Head.Origin.c_str();
	std::string szRecord(szStream);
	size_t iExtensionPos = GetExtension(szStream) - szStream;
	if (iExtensionPos > 0)
		szRecord.resize(iExtensionPos - 1);
	szRecord += ".ocs";
	LogF("Original scenario is %s, creating %s.", szOrigin, szRecord.c_str());
	if (!C4Group_CopyItem(szOrigin, szRecord.c_str(), false, false))
		return std::nullopt;

	// Merge initial
	if (!Grp.Open(szRecord.c_str()) ||
	    !Grp.Merge(szInitial.c_str()))
		return std::nullopt;

	// Process other files in stream
	chunkIter->Delete();
	chunkIter = Playback.chunks.erase(chunkIter);
	while (chunkIter != Playback.chunks.end())
		if (chunkIter->Type == RCT_File)
		{
			LogF("Inserting %s...", chunkIter->Filename.c_str());
			std::string Temp = chunkIter->Filename;
			MakeTempFilename(&Temp);
			if (!chunkIter->pFileData->SaveToFile(Temp.c_str()))
				return std::nullopt;
			if (!Grp.Move(Temp.c_str(), chunkIter->Filename.c_str()))
				return std::nullopt;
			chunkIter = Playback.chunks.erase(chunkIter);
		}
		else
			chunkIter++;

	// Write record data
	StdBuf RecordData = Playback.ReWriteBinary();
	if (!Grp.Add(C4CFN_CtrlRec, RecordData, false, true))
		return std::nullopt;

	// Done
	Log("Writing record file...");
	Grp.Close();
	return szRecord;
}
