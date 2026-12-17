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
// game object lists

#ifndef INC_C4GameObjects
#define INC_C4GameObjects

#include "landscape/C4PathFinder.h"
#include "object/C4FindObject.h"
#include "object/C4ObjectList.h"
#include "object/C4Sector.h"

#include <array>
#include <functional>
#include <unordered_set>

class C4DefList;

// Main object list class
class C4GameObjects : public C4NotifyingObjectList
{
public:
	struct Lifecycle
	{
		class C4ObjectPresentation &presentation;
		C4TransferZones &transferZones;
		std::function<void(C4Object *)> clearPointers;
		std::function<void(int32_t, int32_t)> createBubble;
	};
	using ContentFactory = std::function<C4Object *(C4PropList *, C4Object *)>;
	C4GameObjects(C4Landscape &landscape, const class C4MaterialMap &materials, class C4PXSSystem &particles,
	              const struct C4SimulationClock &clock, C4AulScriptEngine &scripts, C4DefList &definitions,
	              Lifecycle lifecycle, ContentFactory createContent, std::function<C4Player *(int32_t)> findPlayer);
	~C4GameObjects() override; // destructor
	void Default() override;
	void Init();
	void Clear(bool fClearInactive); // clear objects
	// Don't use default parameters so we get a correct vtbl entry
	// Don't clear internal objects, because they should not be cleared on section load
	void Clear() override { Clear(false); }

private:
	friend class C4Command;
	friend class C4Object;
	friend class C4SolidMask;
	C4Landscape &landscape;
	const C4MaterialMap &materials;
	C4PXSSystem &particles;
	const struct C4SimulationClock &clock;
	C4AulScriptEngine &scripts;
	C4DefList &definitions;
	Lifecycle lifecycle;
	ContentFactory createContent;
	std::function<C4Player *(int32_t)> findPlayer;
	void DeleteList(C4ObjectList &list);
	friend class C4ObjectVisit;
	bool marker_in_use{false};
	uint32_t GetNextMarker();
	uint32_t LastUsedMarker; // Last used value for C4Object::Marker

public:
	bool ResortPending = false; // Saved as ResortAnyObj. Defer list changes until after object execution.
	C4PathFinder PathFinder;
	C4LSectors Sectors; // Section object lists
	C4ObjectList InactiveObjects; // Inactive objects (Status=2)
	C4ObjectList ForeObjects; // Objects in foreground (C4D_Foreground)

	// Inactive objects retain their definitions, graphics and ownership.
	std::array<C4ObjectList *, 2> AllLists() { return {this, &InactiveObjects}; }

	using C4ObjectList::Add;
	bool Add(C4Object *game_object); // Add object
	bool Remove(C4Object *game_object) override; // Clear pointers to object

	using C4ObjectList::CompileFunc;
	void CompileFunc(StdCompiler *pComp, bool skip_player_objects, C4ValueNumbers *);
	void Deactivate(C4Object *object, bool clearPointers);
	void Reactivate(C4Object *object);
	void ClearObjectReferences(C4Object *target);
	void RemoveDeletedObjects();
	void CrossCheck(bool collection_tick); // Various collision-checks
	void Synchronize(); // Network synchronization
	void UpdateSolidMasks();

	C4Object *ObjectPointer(int32_t object_number) const; // Object pointer by number
	C4Object* SafeObjectPointer(int32_t object_number) const;

	int PostLoad(bool keep_inactive_objects, C4ValueNumbers *);
	void Denumerate(C4ValueNumbers *);

	void UpdateScriptPointers(); // Update pointers to C4AulScript *
	C4Value GRBroadcast(const char *function_name, C4AulParSet *parameters = nullptr, bool pass_error = false, bool reject_test = false);

	void UpdatePos(C4Object *game_object);
	void UpdatePosResort(C4Object *game_object);

	void FixObjectOrder(); // Called after loading: Resort any objects that are out of order
	void ResortUnsorted(); // Resort any objects with unsorted-flag set into lists

	void DeleteObjects(bool delete_inactive_objects); // Delete all objects and links

	bool ValidateOwners(const C4PlayerList &players) override;
	bool AssignInfo(const C4PlayerList &players) override;
	void AssignLightRange();
	void SyncClearance();
	void ResetAudibility();
	void OnSynchronized();
	void SetOCF();
};

// A script callback can start another scan before the current one finishes.
// Only nested scans need private storage. Never iterate the set for game order.
class C4ObjectVisit
{
	C4GameObjects &objects;
	uint32_t marker = 0;
	std::unique_ptr<std::unordered_set<C4Object *>> nested;
public:
	explicit C4ObjectVisit(C4GameObjects &objects);
	~C4ObjectVisit();
	C4ObjectVisit(const C4ObjectVisit &) = delete;
	bool FirstVisit(C4Object *object);
};

#endif
