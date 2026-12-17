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

/* That which fills the world with life */

#ifndef INC_C4Object
#define INC_C4Object

#include "graphics/C4Facet.h"
#include "object/C4Id.h"
#include "object/C4ObjectHandle.h"
#include "object/C4ObjectPtr.h"
#include "object/C4Sector.h"
#include "object/C4Shape.h"
#include "script/C4PropList.h"
#include "script/C4Value.h"

#include <memory>
#include <vector>

/* Object status */

constexpr int32_t C4OS_DELETED  = 0;
constexpr int32_t C4OS_NORMAL   = 1;
constexpr int32_t C4OS_INACTIVE = 2;

/* Action.Dir is the direction the object is actually facing. */

constexpr int32_t DIR_None  = 0;
constexpr int32_t DIR_Left  = 0;
constexpr int32_t DIR_Right = 1;

/* Action.ComDir tells an active object which way it ought to be going.
   If you set the ComDir to COMD_Stop, the object won't sit still immediately
   but will try to slow down according to it's current Action. ComDir values
   circle clockwise from COMD_Up 1 through COMD_UpLeft 8. */

constexpr int32_t COMD_None      = -1;
constexpr int32_t COMD_Stop      = 0;
constexpr int32_t COMD_Up        = 1;
constexpr int32_t COMD_UpRight   = 2;
constexpr int32_t COMD_Right     = 3;
constexpr int32_t COMD_DownRight = 4;
constexpr int32_t COMD_Down      = 5;
constexpr int32_t COMD_DownLeft  = 6;
constexpr int32_t COMD_Left      = 7;
constexpr int32_t COMD_UpLeft    = 8;

/* Visibility values tell conditions for an object's visibility */

constexpr uint32_t VIS_All         = 0;
constexpr uint32_t VIS_None        = 1;
constexpr uint32_t VIS_Owner       = 2;
constexpr uint32_t VIS_Allies      = 4;
constexpr uint32_t VIS_Enemies     = 8;
constexpr uint32_t VIS_Select      = 16;
constexpr uint32_t VIS_God         = 32;
constexpr uint32_t VIS_LayerToggle = 64;
constexpr uint32_t VIS_OverlayOnly = 128;
constexpr uint32_t VIS_Editor      = 256;


class C4Action
{
public:
	C4Action();
	~C4Action();
public:
	// Synced simulation state
	int32_t Dir;
	int32_t ComDir;
	int32_t Time;
	int32_t Data;
	int32_t Phase,PhaseDelay;
	int32_t t_attach; // SyncClearance-NoSave //
	C4ObjectPtr Target,Target2;

	// Client-only render/animation cache (NoSave; must never affect simulation).
	// Recomputed by C4Object::UpdateFace(), UpdateGraphics(), and UpdateActionFace().
	int32_t DrawDir; // NoSave // - needs to be calculated for old-style objects.txt anyway
	C4Facet Facet; // NoSave //
	int32_t FacetX,FacetY; // NoSave //
	StdMeshInstanceAnimationNode* Animation; // NoSave //
public:
	void Default();
	void CompileFunc(StdCompiler *pComp);
};

class C4Object: public C4PropListNumbered
{
	friend class C4LSectors;  // owns sector bookkeeping: old_x, old_y, Area
	friend class C4SolidMask; // reads SolidMask, HalfVehicleSolidMask; updates iLastAttachMovementFrame
public:
	// Client-only previous-tick snapshot for sub-tick render interpolation (NoSave).
	// Must never be read from Execute() or any deterministic simulation/sync path.
	struct RenderInterp
	{
		float prev_x{0.0f};
		float prev_y{0.0f};
		float prev_r{0.0f};
		bool valid{false};

		void Snapshot(C4Real x, C4Real y, C4Real r)
		{
			prev_x = fixtof(x);
			prev_y = fixtof(y);
			prev_r = fixtof(r);
			valid = true;
		}
		void Reset(C4Real x, C4Real y, C4Real r)
		{
			prev_x = fixtof(x);
			prev_y = fixtof(y);
			prev_r = fixtof(r);
			valid = false;
		}
		void SnapRotation(float r) { prev_r = r; }
	};
private:
	class C4GameObjects &gameObjects;
	void UpdateInMat();
	void Splash();
	void RemoveSolidMask(bool fBackupAttachment); // Remove solid mask data, if existing
	void MovementDigFreeTargetArea(); // Dig the area free, according to action data
public:
	explicit C4Object(class C4GameObjects &objects);
	~C4Object() override;

	// --- Hot simulation header (read in CrossCheck / FindObjects / Execute loops) ---
	uint32_t OCF;
	int32_t Category;
	C4ObjectPtr Contained;
	uint32_t Marker; // Rebuilt/transient search marker used by Objects::CrossCheck and C4FindObject - NoSave

	// --- Position, velocity & adjacent render interpolation ---
private:
	C4Real fix_x, fix_y, fix_r; // SyncClearance-Fix; private so external callers use ForcePosition()/MovePosition()
public:
	C4Real xdir, ydir, rdir;
private:
	RenderInterp interp; // Client-only (NoSave); kept adjacent to fix_* for per-tick snapshot locality

	// --- Sector bookkeeping (rebuilt cache, NoSave; owned by C4LSectors via UpdatePos) ---
	int32_t old_x, old_y;
	C4LArea Area;

	// --- Collision shape (leading 16B C4Rect stays near the hot header; inline up to 12 vertices) ---
public:
	C4Shape Shape;
	bool fOwnVertices; // if set, vertices aren't restored from def but from end of own vtx list

	// --- Core synced simulation & gameplay state ---
	C4ID id;
	C4Def *Def;
	int32_t Owner;
	int32_t Controller;
	int32_t LastEnergyLossCausePlayer; // last player that caused an energy loss to this Clonk (used to trace kills when player tumbles off a cliff, etc.)
	int32_t Mass, OwnMass;
	int32_t Damage;
	int32_t Energy;
	int32_t Breath;
	bool Mobile;
	bool InLiquid;
	bool EntranceStatus;
	bool CrewDisabled; // CrewMember-functionality currently disabled
	C4ObjectPtr Layer;
	C4Action Action;
	C4NotifyingObjectList Contents;
	C4Effect *pEffects; // linked list of effects
	C4Command *Command;
	C4ObjectInfo *Info;
	std::string nInfo;
protected:
	bool OnFire;
	int32_t Con;
	int32_t Plane;
	bool Alive;

	// --- SolidMask configuration (synced) & rebuilt landscape cache (NoSave) ---
private:
	C4TargetRect SolidMask;
	bool HalfVehicleSolidMask;
	int32_t iLastAttachMovementFrame; // last frame in which Attach-movement by a SolidMask was done
protected:
	std::unique_ptr<C4SolidMask> pSolidMaskData; // Rebuilt cache - NoSave

	// --- Synced visual & lighting state (saved in CompileFunc, script-accessible) ---
private:
	// Private to maintain the pGraphics <-> pMeshInstance invariant and overlay lifetime
	// (especially across def hot-reload via OnGraphicsDestroyed()).
	C4DefGraphics *pGraphics; // currently set object graphics
	std::unique_ptr<StdMeshInstance> pMeshInstance; // Instance for mesh-type objects
	class C4GraphicsOverlay *pGfxOverlay; // singly linked list of overlay graphics
public:
	uint32_t Color;
	uint32_t ColorMod; // color by which the object-drawing is modulated
	uint32_t BlitMode; // extra blitting flags (like additive, ClrMod2, etc.)
	C4Rect PictureRect;
	std::unique_ptr<C4DrawTransform> pDrawTransform; // assigned drawing transformation
	int32_t lightRange;
	int32_t lightFadeoutRange;
	uint32_t lightColor;

	// --- NoSave: sync-cleared state (reset at save/join points by SyncClearance) ---
	int32_t InMat; // SyncClearance-NoSave //
	uint32_t t_contact; // SyncClearance-NoSave //
	std::unique_ptr<class C4ObjectMenu> Menu; // SyncClearance-NoSave //
	std::unique_ptr<C4MaterialList> MaterialContents; // SyncClearance-NoSave //

	// --- NoSave: transient engine lifecycle flags ---
	int32_t RemovalDelay; // NoSave //
	bool Unsorted; // NoSave //
	bool Initializing; // NoSave //
private:
	friend class C4ObjectPtr;
	bool mayHaveDirectReferences{false}; // NoSave, conservative for the entire lifetime
public:

	// --- NoSave: client-only presentation state (must never affect simulation or sync) ---
	C4Facet TopFace; // NoSave //
	int32_t Audible, AudiblePan, AudiblePlayer; // NoSave //
	// particle lists that are bound to this object (either in front of or behind it)
	class C4ParticleList *FrontParticles, *BackParticles;
	void ClearParticleLists();
public:
	void Resort();
	void SetPlane(int32_t z) { if (z) Plane = z; Resort(); }
	int32_t GetPlane() const { return Plane; }
	int32_t GetSolidMaskPlane() const;
	void SetCommand(int32_t iCommand, C4Object *pTarget, C4Value iTx, int32_t iTy=0, C4Object *pTarget2=nullptr, bool fControl=false, C4Value iData=C4VNull, int32_t iRetries=0, C4String *szText=nullptr);
	void SetCommand(int32_t iCommand, C4Object *pTarget=nullptr, int32_t iTx=0, int32_t iTy=0, C4Object *pTarget2=nullptr, bool fControl=false, C4Value iData=C4VNull, int32_t iRetries=0, C4String *szText=nullptr)
	{ SetCommand(iCommand, pTarget, C4VInt(iTx), iTy, pTarget2, fControl, iData, iRetries, szText); }
	bool AddCommand(int32_t iCommand, C4Object *pTarget, C4Value iTx, int32_t iTy=0, int32_t iUpdateInterval=0, C4Object *pTarget2=nullptr, bool fInitEvaluation=true, C4Value iData=C4VNull, bool fAppend=false, int32_t iRetries=0, C4String *szText=nullptr, int32_t iBaseMode=0);
	bool AddCommand(int32_t iCommand, C4Object *pTarget=nullptr, int32_t iTx=0, int32_t iTy=0, int32_t iUpdateInterval=0, C4Object *pTarget2=nullptr, bool fInitEvaluation=true, C4Value iData=C4VNull, bool fAppend=false, int32_t iRetries=0, C4String *szText=nullptr, int32_t iBaseMode=0)
	{ return AddCommand(iCommand, pTarget, C4VInt(iTx), iTy, iUpdateInterval, pTarget2, fInitEvaluation, iData, fAppend, iRetries, szText, iBaseMode); }
	C4Command *FindCommand(int32_t iCommandType) const; // find a command of the given type
	void ClearCommand(C4Command *pUntil);
	void ClearCommands();
	void DrawSelectMark(C4TargetFacet &cgo) const;
	void UpdateActionFace();
	void SyncClearance();
	void SetSolidMask(int32_t iX, int32_t iY, int32_t iWdt, int32_t iHgt, int32_t iTX, int32_t iTY);
	void SetHalfVehicleSolidMask(bool set);
	bool CheckSolidMaskRect(); // clip bounds of SolidMask in graphics - return whether the solidmask still exists
	bool MenuCommand(const char *szCommand);

	void Clear();
	void ClearInfo(C4ObjectInfo *pInfo);
	bool AssignInfo(const C4PlayerList &players);
	bool ValidateOwner(const C4PlayerList &players);
	bool AssignLightRange();
	void DrawPicture(C4Facet &cgo, bool fSelected=false, C4DrawTransform* transform=nullptr);
	void Picture2Facet(C4FacetSurface &cgo); // set picture to facet, or create facet in current size and draw if specific states are being needed
	void Default();
	bool Init(const C4PlayerList &players, C4PropList *ndef, C4Object *pCreator,
	          int32_t owner, C4ObjectInfo *info,
	          int32_t nx, int32_t ny, int32_t nr,
	          C4Real nxdir, C4Real nydir, C4Real nrdir, int32_t iController);
	void CompileFunc(StdCompiler *pComp, C4ValueNumbers *);
	void Denumerate(C4ValueNumbers *) override;
	void DrawLine(C4TargetFacet &cgo, int32_t at_player);
	bool SetPhase(int32_t iPhase);
	void AssignRemoval(bool exit_contents = false);
	enum DrawMode { ODM_Normal=0, ODM_Overlay=1, ODM_BaseOnly=2 };
	void Draw(C4TargetFacet &cgo, int32_t iByPlayer = -1, DrawMode eDrawMode=ODM_Normal, float offX=0, float offY=0);
	void DrawTopFace(C4TargetFacet &cgo, int32_t iByPlayer = -1, DrawMode eDrawMode=ODM_Normal, float offX=0, float offY=0);
	void DrawActionFace(C4TargetFacet &cgo, float offX, float offY, float render_r) const;
	void DrawFace(C4TargetFacet &cgo, float offX, float offY, int32_t iPhaseX=0, int32_t iPhaseY=0) const;
	void DrawFaceImpl(C4TargetFacet &cgo, bool action, float fx, float fy, float fwdt, float fhgt, float tx, float ty, float twdt, float thgt, C4DrawTransform* transform) const;
	void Execute();
	void ClearPointers(C4Object *ptr);
	bool ExecMovement();
	void ExecAction();
	bool ExecLife();
	bool ExecuteCommand();
	void AssignDeath(bool fForced); // assigns death - if forced, it's killed even if an effect stopped this
	void ContactAction();
	void NoAttachAction();
	void DoMovement();
	void Stabilize();
	void SetOCF();
	void UpdateOCF(); // Update fluctuant OCF
	void UpdateShape(bool bUpdateVertices=true);
	void NormalizePosition();
	void UpdatePos(); // pos/shape changed
	void UpdateSolidMask(bool fRestoreAttachedObjects);
	void UpdateMass();
	bool ChangeDef(C4ID idNew);
	void UpdateFace(bool bUpdateShape, bool fTemp=false);
	void UpdateGraphics(bool fGraphicsChanged, bool fTemp=false); // recreates solidmasks (if fGraphicsChanged), validates Color
	void UpdateFlipDir(); // applies new flipdir to draw transform matrix; creates/deletes it if necessary
	bool At(int32_t ctx, int32_t cty) const;
	bool At(int32_t ctx, int32_t cty, uint32_t &ocf) const;
	void GetOCFForPos(int32_t ctx, int32_t cty, uint32_t &ocf) const;
	bool CloseMenu(bool fForce);
	bool ActivateMenu(int32_t iMenu, int32_t iMenuSelect=0, int32_t iMenuData=0, int32_t iMenuPosition=0, C4Object *pTarget=nullptr);
	struct MaterialContact
	{
		int32_t material, vertex, x, y, direction;
	};
	int32_t ContactCheck(int32_t at_x, int32_t at_y, uint32_t *border_hack_contacts = nullptr,
	                     bool collide_halfvehic = false, std::vector<MaterialContact> *material_contacts = nullptr);
	bool Contact(int32_t cnat);
	void StopAndContact(C4Real & ctco, C4Real limit, C4Real & speed, int32_t cnat);
	enum { SAC_StartCall = 1, SAC_EndCall = 2, SAC_AbortCall = 4 };
	C4PropList* GetAction() const;
	bool SetAction(C4PropList * Act, C4Object *pTarget=nullptr, C4Object *pTarget2=nullptr, int32_t iCalls = SAC_StartCall | SAC_AbortCall, bool fForce = false);
	bool SetActionByName(C4String * ActName, C4Object *pTarget=nullptr, C4Object *pTarget2=nullptr, int32_t iCalls = SAC_StartCall | SAC_AbortCall, bool fForce = false);
	bool SetActionByName(const char * szActName, C4Object *pTarget=nullptr, C4Object *pTarget2=nullptr, int32_t iCalls = SAC_StartCall | SAC_AbortCall, bool fForce = false);
	void SetDir(int32_t tdir);
	void SetCategory(int32_t Category) { this->Category = Category; Resort(); SetOCF(); }
	int32_t GetProcedure() const;
	bool Enter(C4Object *pTarget, bool fCalls=true, bool fCopyMotion=true, bool *pfRejectCollect=nullptr);
	bool Exit(int32_t iX=0, int32_t iY=0, int32_t iR=0, C4Real iXDir=Fix0, C4Real iYDir=Fix0, C4Real iRDir=Fix0, bool fCalls=true);
	void CopyMotion(C4Object *from);
	void ForcePosition(C4Real target_x, C4Real target_y);
	void MovePosition(int32_t dx, int32_t dy);
	void MovePosition(C4Real dx, C4Real dy);
	void DoMotion(int32_t mx, int32_t my);
	bool ActivateEntrance(int32_t by_plr, C4Object *by_obj);
	void DoDamage(int32_t iLevel, int32_t iCausedByPlr, int32_t iCause);
	void DoEnergy(int32_t iChange, bool fExact, int32_t iCause, int32_t iCausedByPlr);
	void UpdatLastEnergyLossCause(int32_t iNewCausePlr);
	void DoBreath(int32_t iChange);
	void DoCon(int32_t iChange, bool grow_from_center);
	int32_t GetCon() const { return Con; }
	void DoExperience(int32_t change);
	bool Promote(int32_t torank, bool exception, bool fForceRankName);
	bool Push(C4Real txdir, C4Real dforce, bool fStraighten);
	bool Lift(C4Real tydir, C4Real dforce);
	void Fling(C4Real txdir, C4Real tydir, bool fAddSpeed); // set/add given speed to current, setting jump/tumble-actions
	C4Object* CreateContents(C4PropList *);
	bool CreateContentsByList(C4IDList &idlist);
	uint8_t GetArea(int32_t &aX, int32_t &aY, int32_t &aWdt, int32_t &aHgt) const;
	inline int32_t addtop() const { return std::max<int32_t>(18-Shape.Hgt,0); } // Minimum top action size for build check
	inline int32_t Left() const { return GetX()+Shape.x; } // left border of shape
	inline int32_t Top() const { return GetY()+Shape.y-addtop(); } // top border of shape (+build-top)
	inline int32_t Width() const { return Shape.Wdt; } // width of shape
	inline int32_t Height() const { return Shape.Hgt+addtop(); } // height of shape (+build-top)
	const class C4Landscape &GetLandscape() const;
	inline int32_t GetX() const { return fixtoi(fix_x); }
	inline int32_t GetY() const { return fixtoi(fix_y); }
	inline int32_t GetR() const { return fixtoi(fix_r); }
	inline C4Real GetFixedX() const { return fix_x; }
	inline C4Real GetFixedY() const { return fix_y; }
	inline C4Real GetFixedR() const { return fix_r; }
	const C4LArea &GetArea() const { return Area; }
	const C4TargetRect &GetSolidMask() const { return SolidMask; }
	bool HasHalfVehicleSolidMask() const { return HalfVehicleSolidMask; }
	void SaveRenderInterpolationState() { interp.Snapshot(fix_x, fix_y, fix_r); }
	void ResetRenderInterpolation() { interp.Reset(fix_x, fix_y, fix_r); }
	float GetRenderX() const;
	float GetRenderY() const;
	float GetRenderR() const;
	uint8_t GetEntranceArea(int32_t &aX, int32_t &aY, int32_t &aWdt, int32_t &aHgt) const;
	uint8_t GetMomentum(C4Real &rxdir, C4Real &rydir) const;
	C4Real GetSpeed() const;
	std::string GetDataString();
	void SetName (const char *NewName = nullptr) override;
	int32_t GetValue(C4Object *pInBase, int32_t iForPlayer);
	bool SetOwner(int32_t iOwner, const C4PlayerList &players);
	bool SetLightRange(int32_t iToRange, int32_t iToFadeoutRange);
	uint32_t GetLightColor() const { return lightColor; }
	bool SetLightColor(uint32_t iValue);
	void SetOnFire(bool OnFire) override { this->OnFire = OnFire; SetOCF(); }
	bool GetOnFire() const { return OnFire; }
	void SetAlive(bool Alive) { this->Alive = Alive; SetOCF(); }
	bool GetAlive() const { return Alive; }
	void UpdateLight();
	void SetAudibilityAt(C4TargetFacet &cgo, int32_t iX, int32_t iY, int32_t player);
	bool IsVisible(int32_t iForPlr, bool fAsOverlay) const;  // return whether an object is visible for the given player
	void SetRotation(int32_t nr);
	void PrepareDrawing() const;  // set blit modulation and/or additive blitting
	void FinishedDrawing() const; // reset any modulation
	void DrawSolidMask(C4TargetFacet &cgo) const;     // draw topface image only
	bool Collect(C4Object *pObj);           // add object to contents if it can be carried - no OCF and range checks are done!
	bool GrabInfo(C4Object *pFrom);         // grab info object from other object
	bool ShiftContents(bool fShiftBack, bool fDoCalls); // rotate through contents
	void DirectComContents(C4Object *pTarget, bool fDoCalls);   // direct com: scroll contents to given ID
	void GetParallaxity(int32_t *parX, int32_t *parY) const;
	bool GetDrawPosition(const C4TargetFacet & cgo, float & resultx, float & resulty, float & resultzoom) const; // converts the object's position into screen coordinates
	bool GetDrawPosition(const C4TargetFacet & cgo, float x, float y, float zoom, float & resultx, float & resulty, float & resultzoom) const; // converts object coordinates into screen coordinates
	bool IsInLiquidCheck() const;                        // returns whether the Clonk is within liquid material
	void UpdateInLiquid(); // makes splash when a liquid is entered
	void GrabContents(C4Object *pFrom); // grab all contents that don't reject it
	bool GetDragImage(C4Object **drag_object, C4Def **drag_id) const; // return true if object is draggable; assign drag_object/drag_id to gfx to be used for dragging
	int32_t AddObjectAndContentsToArray(C4ValueArray *target_array, int32_t index=0); // add self, contents and child contents count recursively to value array. Return index after last added item.

protected:
	void SideBounds(C4Real &target_x);       // apply bounds at side; regarding bourder bound and pLayer
	void VerticalBounds(C4Real &target_y);   // apply bounds at top and bottom; regarding border bound and pLayer

public:
	void BoundsCheck(C4Real &target_x, C4Real &target_y) // do bound checks, correcting target positions as necessary and doing contact-calls
	{ SideBounds(target_x); VerticalBounds(target_y); }

	bool DoSelect(); // cursor callback if not disabled
	void UnSelect(); // unselect callback
	void GetViewPos(float &riX, float &riY, float tx, float ty, const C4Facet &fctViewport) const;
	void GetViewPosPar(float &riX, float &riY, float tx, float ty, const C4Facet &fctViewport) const;   // get position this object is seen at, calculating parallaxity
	bool PutAwayUnusedObject(C4Object *pToMakeRoomForObject); // either directly put the least-needed object away, or add a command to do it - return whether successful

	C4DefGraphics *GetGraphics() const { return pGraphics; } // return current object graphics
	StdMeshInstance *GetMeshInstance() const { return pMeshInstance.get(); }
	class C4GraphicsOverlay *GetGraphicsOverlayList() const { return pGfxOverlay; }
	bool SetGraphics(const char *szGraphicsName=nullptr, C4Def *pSourceDef=nullptr);      // set used graphics for object; if szGraphicsName or *szGraphicsName are nullptr, the default graphics of the given def are used; pSourceDef defaults to own def
	bool SetGraphics(C4DefGraphics *pNewGfx, bool fUpdateData);      // set used graphics for object
	void OnGraphicsDestroyed(const C4DefGraphics *pDestroyedGfx, bool fAllowDefaultFallback);
	void RemoveGraphicsOverlaysFor(const C4DefGraphics *pGfx);

	class C4GraphicsOverlay *GetGraphicsOverlay(int32_t iForID) const;  // get specified gfx overlay
	class C4GraphicsOverlay *GetGraphicsOverlay(int32_t iForID, bool fCreate);  // get specified gfx overlay; create if not existant and specified
	bool RemoveGraphicsOverlay(int32_t iOverlayID);                             // remove specified overlay from the overlay list; return if found
	bool HasGraphicsOverlayRecursion(const C4Object *pCheckObj) const; // returns whether, at any overlay recursion depth, the given object appears as an MODE_Object-overlay
	void UpdateScriptPointers(); // update ptrs to C4AulScript *

	bool StatusActivate();   // put into active list
	bool StatusDeactivate(bool fClearPointers); // put into inactive list

	void ClearContentsAndContained(bool fDoCalls=true); // exit from container and eject contents (doing calbacks)

	bool AdjustWalkRotation(int32_t iRangeX, int32_t iRangeY, int32_t iSpeed);

	std::string GetInfoString(); // return def desc plus effects

	bool CanConcatPictureWith(C4Object *pOtherObject) const; // return whether this object should be grouped with the other in activation lists, contents list, etc.

	bool IsMoveableBySolidMask(int ComparisonPlane) const;

	// This function is used for:
	// -Objects to be removed when a player is removed
	// -Objects that are not to be saved in "SaveScenario"-mode
	bool IsPlayerObject(int32_t iPlayerNumber=NO_OWNER) const;// true for any object that belongs to any player (NO_OWNER) or a specified player

	// This function is used for:
	// -Objects that are not to be saved in "SaveScenario"-mode
	bool IsUserPlayerObject();// true for any object that belongs to any player (NO_OWNER) or a specified player

	// overloaded from C4PropList
	C4Object * GetObject() override { return this; }
	C4Object const * GetObject() const override { return this; }
	void SetPropertyByS(C4String * k, const C4Value & to) override;
	void ResetProperty(C4String * k) override;
	bool GetPropertyByS(const C4String *k, C4Value *pResult) const override;
	C4ValueArray * GetProperties() const override;

	C4ObjectHandle GetHandle() { return Status ? handles.Bind(*this) : C4ObjectHandle{}; }

private:
	friend class C4Game;
	friend class C4Command;
	friend class C4GameObjects;
	C4ObjectHandle::Source handles; // NoSave, allocated lazily for observed objects
};

#endif
