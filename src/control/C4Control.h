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

/* Control packets contain all player input in the message queue */

#ifndef INC_C4Control
#define INC_C4Control

#include "control/C4PlayerControl.h"
#include "control/C4PlayerInfo.h"
#include "gui/C4KeyboardInput.h"
#include "network/C4PacketBase.h"
#include "network/C4Client.h"
#include "object/C4Id.h"
#include "object/C4ObjectList.h"

// *** control base classes

class C4ControlPacket : public C4PacketBase
{
public:
	C4ControlPacket();
	~C4ControlPacket() override;

protected:
	int32_t iByClient;

public:
	int32_t getByClient() const { return iByClient; }
	bool LocalControl() const;
	bool HostControl() const { return iByClient == C4ClientIDHost; }

	void SetByClient(int32_t iByClient);

	virtual bool PreExecute() const { return true; }
	virtual void Execute() const = 0;
	virtual void PreRec(C4Record *pRecord) { }

	// allowed in lobby (without dynamic loaded)?
	virtual bool Lobby() const { return false; }
	// allowed as direct/private control?
	virtual bool Sync() const { return true; }

	void CompileFunc(StdCompiler *pComp) override;
};

#define DECLARE_C4CONTROL_VIRTUALS \
  void Execute() const override; \
  void CompileFunc(StdCompiler *pComp) override;

class C4Control : public C4PacketBase
{
public:
	C4Control();
	~C4Control() override;

protected:
	C4PacketList Pkts;

public:

	void Clear();

	// packet list wrappers
	C4IDPacket *firstPkt() const { return Pkts.firstPkt(); }
	C4IDPacket *nextPkt(C4IDPacket *pPkt) const { return Pkts.nextPkt(pPkt); }

	void AddHead(C4PacketType eType, std::unique_ptr<C4ControlPacket> pCtrl) { Pkts.AddHead(eType, std::move(pCtrl)); }
	void Add(C4PacketType eType, std::unique_ptr<C4ControlPacket> pCtrl)  { Pkts.Add(eType, std::move(pCtrl)); }

	void Take(C4Control &Ctrl) { Pkts.Take(Ctrl.Pkts); }
	void Append(const C4Control &Ctrl) { Pkts.Append(Ctrl.Pkts); }
	void Copy(const C4Control &Ctrl) { Clear(); Pkts.Append(Ctrl.Pkts); }
	void Delete(C4IDPacket *pPkt) { Pkts.Delete(pPkt); }

	// control execution
	bool PreExecute() const;
	void Execute() const;
	void PreRec(C4Record *pRecord) const;

	void CompileFunc(StdCompiler *pComp) override;
};

// *** control packets

enum C4CtrlValueType
{
	C4CVT_None = -1,
	C4CVT_ControlRate = 0,
	C4CVT_DisableDebug = 1,
	C4CVT_MaxPlayer = 2,
	C4CVT_TeamDistribution = 3,
	C4CVT_TeamColors = 4,
};

class C4ControlSet : public C4ControlPacket // sync, lobby
{
public:
	C4ControlSet() = default;
	C4ControlSet(C4CtrlValueType eValType, int32_t iData)
			: eValType(eValType), iData(iData)
	{ }
protected:
	C4CtrlValueType eValType{C4CVT_None};
	int32_t iData{0};
public:
	// C4CVT_TeamDistribution and C4CVT_TeamColors are lobby-packets
	bool Lobby() const override { return eValType == C4CVT_TeamDistribution || eValType == C4CVT_TeamColors; }

	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlScript : public C4ControlPacket // sync
{
public:
	enum { SCOPE_Console=-2, SCOPE_Global=-1 }; // special scopes to be passed as target objects

	C4ControlScript() = default;
	C4ControlScript(const char *szScript, int32_t iTargetObj, bool fUseVarsFromCallerContext = false, bool editor_select_result = false)
			: iTargetObj(iTargetObj), fUseVarsFromCallerContext(fUseVarsFromCallerContext), Script(szScript ? szScript : ""), editor_select_result(editor_select_result)
	{ }
protected:
	int32_t iTargetObj{-1};
	bool fUseVarsFromCallerContext{false};
	bool editor_select_result; // if true and executed script from local client in editor mode, select the object returned by this script
	std::string Script;
public:
	void SetTargetObj(int32_t iObj) { iTargetObj = iObj; }
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlMsgBoardReply : public C4ControlPacket // sync
{
public:
	C4ControlMsgBoardReply()
		: player(NO_OWNER)
	{}
	C4ControlMsgBoardReply(const char *reply, int32_t target, int32_t player)
		: target(target), player(player)
	{
		if (reply) this->reply = reply;
	}

private:
	std::optional<std::string> reply; // nothing if the query was cancelled
	int32_t target{-1};
	int32_t player;

public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlMsgBoardCmd : public C4ControlPacket // sync
{
public:
	C4ControlMsgBoardCmd()
		: player(NO_OWNER)
	{}
	C4ControlMsgBoardCmd(const char *command, const char *parameter, int32_t player)
		: command(command ? command : ""), parameter(parameter ? parameter : ""), player(player)
	{}

private:
	std::string command;
	std::string parameter;
	int32_t player;

public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlPlayerSelect : public C4ControlPacket // sync
{
public:
	C4ControlPlayerSelect() = default;
	C4ControlPlayerSelect(int32_t iPlr, const C4ObjectList &Objs, bool fIsAlt);
	~C4ControlPlayerSelect() override = default;
protected:
	int32_t iPlr{-1};
	bool fIsAlt{false};
	int32_t iObjCnt{0};
	std::unique_ptr<int32_t[]> pObjNrs;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlPlayerControl : public C4ControlPacket // sync
{
public:
	C4ControlPlayerControl() = default;
	C4ControlPlayerControl(int32_t iPlr, C4PlayerControl::ControlState state, const C4KeyEventData &rExtraData)
			: iPlr(iPlr), state(state), ExtraData(rExtraData) { }
	C4ControlPlayerControl(int32_t iPlr, int32_t iControl, int32_t iExtraData) // old-style menu com emulation
			: iPlr(iPlr), state(C4PlayerControl::CONS_Down), ExtraData(iExtraData,0,0,0,0) { AddControl(iControl,0); }

	struct ControlItem
	{
		int32_t iControl{-1};
		int32_t iTriggerMode{0};
		ControlItem() = default;
		ControlItem(int32_t iControl, int32_t iTriggerMode) : iControl(iControl), iTriggerMode(iTriggerMode) {}
		void CompileFunc(StdCompiler *pComp);
		bool operator ==(const struct ControlItem &cmp) const { return iControl==cmp.iControl && iTriggerMode == cmp.iTriggerMode; }
	};
	typedef std::vector<ControlItem> ControlItemVec;
protected:
	int32_t iPlr{-1};
	int32_t state{C4PlayerControl::CONS_Down};
	C4KeyEventData ExtraData;
	ControlItemVec ControlItems;
public:
	DECLARE_C4CONTROL_VIRTUALS
	void AddControl(int32_t iControl, int32_t iTriggerMode)
	{ ControlItems.emplace_back(iControl, iTriggerMode); }
	const ControlItemVec &GetControlItems() const { return ControlItems; }
	C4PlayerControl::ControlState GetState() const { return static_cast<C4PlayerControl::ControlState>(state); }
	const C4KeyEventData &GetExtraData() const { return ExtraData; }
	void SetExtraData(const C4KeyEventData &new_extra_data) { ExtraData = new_extra_data; }
};

class C4ControlPlayerMouse : public C4ControlPacket // sync
{
public:
	enum Action
	{
		CPM_NoAction = 0,

		CPM_Hover = 0x01,
		CPM_Drop = 0x02
	};

	C4ControlPlayerMouse() : player(NO_OWNER) {}
	static std::unique_ptr<C4ControlPlayerMouse> Hover(const C4Player *player, const C4Object *target, const C4Object *old_target, const C4Object *drag = nullptr);
	static std::unique_ptr<C4ControlPlayerMouse> DragDrop(const C4Player *player, const C4Object *target, const C4Object *drag);

private:
	int32_t action{CPM_NoAction};
	int32_t player;
	int32_t target_obj{0};
	int32_t drag_obj{0};
	int32_t old_obj{0};
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlMenuCommand : public C4ControlPacket // sync
{
public:
	C4ControlMenuCommand() = default;
	C4ControlMenuCommand(int32_t actionID, int32_t player, int32_t menuID, int32_t subwindowID,
	                       C4Object *target, int32_t actionType);
protected:
	int32_t actionID, player, menuID{0}, subwindowID{0}, target, actionType;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlPlayerAction : public C4ControlPacket // sync
{
public:
	enum Action
	{
		CPA_NoAction = 0,

		CPA_Surrender = 0x01,
		CPA_ActivateGoal = 0x02,
		CPA_ActivateGoalMenu = 0x03,
		CPA_Eliminate = 0x04,

		CPA_SetHostility = 0x10,
		CPA_SetTeam = 0x11,
		
		CPA_InitScenarioPlayer = 0x20,
		CPA_InitPlayerControl = 0x21
	};

	C4ControlPlayerAction(const C4Player *source = nullptr);
	static std::unique_ptr<C4ControlPlayerAction> Surrender(const C4Player *source);
	static std::unique_ptr<C4ControlPlayerAction> Eliminate(const C4Player *source);
	static std::unique_ptr<C4ControlPlayerAction> ActivateGoalMenu(const C4Player *source);
	static std::unique_ptr<C4ControlPlayerAction> ActivateGoal(const C4Player *source, const C4Object *target);
	static std::unique_ptr<C4ControlPlayerAction> SetHostility(const C4Player *source, const C4Player *target, bool hostile);
	static std::unique_ptr<C4ControlPlayerAction> SetTeam(const C4Player *source, int32_t team);
	static std::unique_ptr<C4ControlPlayerAction> InitScenarioPlayer(const C4Player *source, int32_t team);
	static std::unique_ptr<C4ControlPlayerAction> InitPlayerControl(const C4Player *source, const C4PlayerControlAssignmentSet *ctrl_set = nullptr);

private:
	Action action{CPA_NoAction};
	int32_t source;
	int32_t target;
	int32_t param_int{0};
	std::optional<std::string> param_str; // name of the control set, if any

	enum IpcParam
	{
		CPA_IPC_HasKeyboard = 1<<0,
		CPA_IPC_HasMouse = 1<<1,
		CPA_IPC_HasGamepad = 1<<2
	};

public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlSyncCheck : public C4ControlPacket // not sync
{
public:
	C4ControlSyncCheck();
protected:
	int32_t Frame;
	int32_t ControlTick;
	int32_t RandomCount;
	int32_t AllCrewPosX;
	int32_t PXSCount;
	int32_t MassMoverIndex;
	int32_t ObjectCount;
	int32_t ObjectEnumerationIndex;
	int32_t SectShapeSum;
public:
	void Set();
	int32_t getFrame() const { return Frame; }
	// the values in the format of the synchronization loss message
	std::string GetDescription() const;
	// a hash of all values, to compare two runs at a glance
	uint32_t GetHash() const;
	bool Sync() const override { return false; }
	DECLARE_C4CONTROL_VIRTUALS
protected:
	static int32_t GetAllCrewPosX();
};

class C4ControlSynchronize : public C4ControlPacket // sync
{
public:
	C4ControlSynchronize(bool fSavePlrFiles = false, bool fSyncClearance = false)
			: fSavePlrFiles(fSavePlrFiles), fSyncClearance(fSyncClearance)
	{ }
protected:
	bool fSavePlrFiles, fSyncClearance;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlClientJoin : public C4ControlPacket // not sync, lobby
{
public:
	C4ControlClientJoin() = default;
	C4ControlClientJoin(const C4ClientCore &Core) : Core(Core) { }
public:
	C4ClientCore Core;
public:
	bool Sync() const override { return false; }
	bool Lobby() const override { return true; }
	DECLARE_C4CONTROL_VIRTUALS
};

enum C4ControlClientUpdType
{
	CUT_None = -1, CUT_Activate = 0, CUT_SetObserver = 1, CUT_SetReady = 2
};

class C4ControlClientUpdate : public C4ControlPacket // sync, lobby
{
public:
	C4ControlClientUpdate() = default;
	C4ControlClientUpdate(int32_t iID, C4ControlClientUpdType eType, int32_t iData = 0)
			: iID(iID), eType(eType), iData(iData)
	{ }
private:
	static const int32_t MinReadyAnnouncementDelay = 1; // seconds that need to pass between ready-state announcements to prevent spam
public:
	int32_t iID{0};
	C4ControlClientUpdType eType{CUT_None};
	int32_t iData{0};
public:
	bool Sync() const override { return false; }
	bool Lobby() const override { return true; }
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlClientRemove : public C4ControlPacket // not sync, lobby
{
public:
	C4ControlClientRemove() = default;
	C4ControlClientRemove(int32_t iID, const char *szReason = "") : iID(iID), strReason(szReason ? szReason : "") { }
public:
	int32_t iID;
	std::string strReason;
public:
	bool Sync() const override { return false; }
	bool Lobby() const override { return true; }
	DECLARE_C4CONTROL_VIRTUALS
};

// control used for initial player info, as well as for player info updates
class C4ControlPlayerInfo : public C4ControlPacket // not sync, lobby
{
public:
	C4ControlPlayerInfo() = default;
	C4ControlPlayerInfo(const C4ClientPlayerInfos &PlrInfo)
			: PlrInfo(PlrInfo)
	{ }
protected:
	C4ClientPlayerInfos PlrInfo;
public:
	const C4ClientPlayerInfos &GetInfo() const { return PlrInfo; }
	bool Sync() const override { return false; }
	bool Lobby() const override { return true; }
	DECLARE_C4CONTROL_VIRTUALS
};

struct C4ControlJoinPlayer : public C4ControlPacket // sync
{
public:
	C4ControlJoinPlayer() = default;
	C4ControlJoinPlayer(const char *szFilename, int32_t iAtClient, int32_t iIDInfo, C4Network2ResCore ResCore);
	C4ControlJoinPlayer(const char *szFilename, int32_t iAtClient, int32_t iIDInfo);
protected:
	std::string Filename;
	int32_t iAtClient{-1};
	int32_t idInfo{-1};
	bool fByRes{false};
	StdBuf PlrData;               // for fByRes == false
	C4Network2ResCore ResCore;    // for fByRes == true
	// What the host knows about players who are not in the game when this one joins. The player
	// infos of the other clients may be older or newer than that.
	int32_t iAbsentLowerTeamPlayers{0}; // how many of them have a team with a lower ID
	std::vector<int32_t> PendingClients; // clients of those who are yet to join
public:
	static void SetAbsentPlayers(const C4Control &Input); // for all joins in the input of the host
	DECLARE_C4CONTROL_VIRTUALS
	bool PreExecute() const override;
	void PreRec(C4Record *pRecord) override;
	void Strip();
};

enum C4ControlEMObjectAction
{
	EMMO_Move,      // move objects by offset
	EMMO_MoveForced,// move objects by offset and ignore HorizontalFixed
	EMMO_Enter,     // enter objects into iTargetObj
	EMMO_Duplicate, // duplicate objects at same position; reset EditCursor
	EMMO_Script,    // execute Script
	EMMO_Remove,    // remove objects
	EMMO_Exit,      // exit objects
	EMMO_Create,    // create a new object (used by C4Game::DropDef)
	EMMO_Transform  // adjust rotation / con of selected object
};

class C4ControlEMMoveObject : public C4ControlPacket // sync
{
public:
	C4ControlEMMoveObject() : tx(Fix0), ty(Fix0) { }
	C4ControlEMMoveObject(C4ControlEMObjectAction eAction, C4Real tx, C4Real ty, C4Object *pTargetObj,
	                      int32_t iObjectNum = 0, std::unique_ptr<int32_t[]> pObjects = nullptr, const char *szScript = nullptr, bool drag_finished = false);
	static std::unique_ptr<C4ControlEMMoveObject> CreateObject(const C4ID &id, C4Real x, C4Real y, C4Object *container);
	~C4ControlEMMoveObject() override;
protected:
	C4ControlEMObjectAction eAction{EMMO_Move}; // action to be performed
	C4Real tx,ty;        // target position
	int32_t iTargetObj{0};   // enumerated ptr to target object
	int32_t iObjectNum{0};   // number of objects moved
	std::unique_ptr<int32_t[]> pObjects;    // pointer on array of objects moved
	std::string StringParam; // script to execute, or ID of object to create
	bool drag_finished{false};    // Movement only: Set when mouse drag operation concluded (i.e. mouse up)
private:
	void MoveObject(C4Object *moved_object, bool move_forced) const;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

enum C4ControlEMDrawAction
{
	EMDT_SetMode,     // set new landscape mode
	EMDT_Brush,       // drawing tool
	EMDT_Fill,        // drawing tool
	EMDT_Line,        // drawing tool
	EMDT_Rect       // drawing tool
};

enum class LandscapeMode;
class C4ControlEMDrawTool : public C4ControlPacket // sync
{
public:
	C4ControlEMDrawTool() = default;
	C4ControlEMDrawTool(C4ControlEMDrawAction eAction, LandscapeMode iMode,
	                    int32_t iX=-1, int32_t iY=-1, int32_t iX2=-1, int32_t iY2=-1, int32_t iGrade=-1,
	                    const char *szMaterial=nullptr, const char *szTexture=nullptr,
	                    const char *szBackMaterial=nullptr, const char *szBackTexture=nullptr);
protected:
	C4ControlEMDrawAction eAction{EMDT_SetMode};  // action to be performed
	LandscapeMode iMode;        // new mode, or mode action was performed in (action will fail if changed)
	int32_t iX{0},iY{0},iX2{0},iY2{0},iGrade{0}; // drawing parameters
	std::string Material; // used material
	std::string Texture;  // used texture
	std::string BackMaterial; // used background material
	std::string BackTexture;  // used background texture
public:
	DECLARE_C4CONTROL_VIRTUALS
};

enum C4ControlMessageType
{
	C4CMT_Normal    = 0,
	C4CMT_Me        = 1,
	C4CMT_Say       = 2,
	C4CMT_Team      = 3,
	C4CMT_Private   = 4,
	C4CMT_Sound     = 5, // "message" is played as a sound instead
	C4CMT_Alert     = 6, // no message. just flash taskbar for inactive clients.
	C4CMT_System    = 10
};

class C4ControlMessage : public C4ControlPacket // not sync, lobby
{
public:
	C4ControlMessage() = default;
	C4ControlMessage(C4ControlMessageType eType, const char *szMessage, int32_t iPlayer = -1, int32_t iToPlayer = -1)
			: eType(eType), iPlayer(iPlayer), iToPlayer(iToPlayer), Message(szMessage ? szMessage : "")
	{ }
protected:
	C4ControlMessageType eType{C4CMT_Normal};
	int32_t iPlayer{-1}, iToPlayer;
	std::string Message;
public:
	bool Sync() const override { return false; }
	bool Lobby() const override { return true; }
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlRemovePlr : public C4ControlPacket // sync
{
public:
	C4ControlRemovePlr() = default;
	C4ControlRemovePlr(int32_t iPlr, bool fDisconnected)
			: iPlr(iPlr), fDisconnected(fDisconnected) { }
protected:
	int32_t iPlr{-1};
	bool fDisconnected{false};
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlDebugRec : public C4ControlPacket // sync
{
public:
	C4ControlDebugRec() = default;
	C4ControlDebugRec(StdBuf &Data)
			: Data(Data) { }
protected:
	StdBuf Data;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

enum C4ControlVoteType
{
	VT_None = -1,
	VT_Cancel,
	VT_Kick,
	VT_Pause
};

class C4ControlVote : public C4ControlPacket
{
public:
	C4ControlVote(C4ControlVoteType eType = VT_None, bool fApprove = true, int iData = 0)
			: eType(eType), fApprove(fApprove), iData(iData)
	{ }

private:
	C4ControlVoteType eType;
	bool fApprove;
	int32_t iData;

public:
	C4ControlVoteType getType() const { return eType; }
	bool isApprove() const { return fApprove; }
	int32_t getData() const { return iData; }

	std::string getDesc() const;
	std::string getDescWarning() const;

	bool Sync() const override { return false; }

	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlVoteEnd : public C4ControlVote
{
public:
	C4ControlVoteEnd(C4ControlVoteType eType = VT_None, bool fApprove = true, int iData = 0)
			: C4ControlVote(eType, fApprove, iData)
	{ }

	bool Sync() const override { return true; }

	DECLARE_C4CONTROL_VIRTUALS
};

struct C4ControlReInitScenario : public C4ControlPacket // sync
{
public:
	C4ControlReInitScenario();
protected:
	StdBuf data;
public:
	DECLARE_C4CONTROL_VIRTUALS
};

class C4ControlEditGraph : public C4ControlPacket // sync
{
public:
	enum Action
	{
		CEG_None=0,
		CEG_SetVertexPos,
		CEG_EditEdge,
		CEG_InsertVertex,
		CEG_InsertEdge,
		CEG_RemoveVertex,
		CEG_RemoveEdge
	};
	C4ControlEditGraph() = default;
	C4ControlEditGraph(const char *path, Action action, int32_t index, int32_t x, int32_t y)
		: path(path ? path : ""), action(action), index(index), x(x), y(y) { }
private:
	std::string path;
	Action action=CEG_None;
	int32_t index=-1, x=0, y=0;
public:
	DECLARE_C4CONTROL_VIRTUALS

	const char *GetPath() const { return path.c_str(); }
	Action GetAction() const { return action; }
	int32_t GetIndex() const { return index; }
	int32_t GetX() const { return x; }
	int32_t GetY() const { return y; }
};

#endif
