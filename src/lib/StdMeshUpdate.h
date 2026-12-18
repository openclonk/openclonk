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

#ifndef INC_StdMeshUpdate
#define INC_StdMeshUpdate

// Keep removed materials alive until meshes and then instances have been
// updated. Otherwise a new material can reuse an old material's address.
class StdMeshMaterialUpdate
{
	friend class StdMeshMatManager;
public:
	StdMeshMaterialUpdate(StdMeshMatManager& manager);

	void Update(StdMesh* mesh) const;
	void Update(StdMeshInstance* instance) const; // note this is NOT recursive

	void Cancel();

private:
	bool WasRemoved(const StdMeshMaterial* material) const;

	StdMeshMatManager& MaterialManager;
	std::map<std::string, StdMeshMaterial, std::less<>> Removed;
};

// This is a helper class to update the underlying StdMesh of certain mesh
// instances. It updated the StdMeshInstance::Mesh pointer, and tries to
// preserve attached meshes, however might not be able to do so in which case
// attached meshes are removed.
class StdMeshUpdate
{
public:
	explicit StdMeshUpdate(std::unique_ptr<StdMesh> old_mesh);

	// Not recursive for attached meshes
	void Update(StdMeshInstance* instance, const StdMesh& new_mesh) const;

	const StdMesh& GetOldMesh() const { return *OldMesh; }

private:
	bool UpdateAnimationNode(StdMeshInstance* instance, StdMeshInstanceAnimationNode* node) const;

	// Attached meshes can still read their parent skeleton during rebinding.
	std::unique_ptr<StdMesh> OldMesh;

	std::vector<std::string> BoneNamesByIndex;
};

// This is a helper class to update the animation state of all mesh instances
// after a definition reload. It tries to keep the animation state by
// animation name and removes animations if that is not possible.
class StdMeshAnimationUpdate
{
public:
	StdMeshAnimationUpdate(const StdMeshSkeletonLoader& skeleton_loader);

	// Note that this is not recursive for attached meshes, and that the
	// pointer to the StdMesh object must already have been fixed with
	// a call to StdMeshUpdate::Update().
	void Update(StdMeshInstance* instance) const;

private:
	bool UpdateAnimationNode(StdMeshInstance* instance, StdMeshInstanceAnimationNode* node) const;

	std::map<const StdMeshAnimation*, std::string> AnimationNames;
};

#endif
