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

/* Textures used by the landscape */

#ifndef INC_C4Texture
#define INC_C4Texture

#include "config/C4Constants.h"
#include "landscape/C4Material.h"
#include "landscape/C4TextureShape.h"
#include "graphics/C4Draw.h"
#include "graphics/C4Surface.h"

class C4Texture
{
	friend class C4TextureMap;
public:
	C4Texture();
	~C4Texture();
	std::shared_ptr<C4Surface> Surface32;
	C4DecodedImage CachedPixels;
	std::shared_ptr<const C4SharedPixels> SharedCachedPixels;
	int SharedCachedWdt{0};
	int SharedCachedHgt{0};
	uint64_t PixelFingerprint{0};

	void SetAverageColor(uint32_t Color) { AvgColor = Color; }
	uint32_t GetAverageColor() const { return AvgColor; }
	void ClearCachedPixels()
	{
		CachedPixels = {};
		SharedCachedPixels.reset();
		SharedCachedWdt = SharedCachedHgt = 0;
	}
	void SetMaterialShape(std::shared_ptr<class C4TextureShape> s) { material_shape = std::move(s); }
	class C4TextureShape *GetMaterialShape() const { return material_shape.get(); }
protected:
	std::string Name;
	uint32_t AvgColor;
	std::shared_ptr<class C4TextureShape> material_shape;
	C4Texture *Next;
};

class C4TexMapEntry
{
	friend class C4TextureMap;
public:
	C4TexMapEntry();
private:
	std::string Material, Texture; // Material is empty if the entry is unused
	int32_t iMaterialIndex;
	C4Material *pMaterial{nullptr};
	C4Pattern MatPattern;
public:
	bool isNull() const { return Material.empty(); }
	const char *GetMaterialName() const { return isNull() ? nullptr : Material.c_str(); }
	const char *GetTextureName() const { return isNull() ? nullptr : Texture.c_str(); }
	int32_t GetMaterialIndex() const { return iMaterialIndex; }
	C4Material *GetMaterial() const { return pMaterial; }
	const C4Pattern &GetPattern() const { return MatPattern; }
	void Clear();
	bool Create(const char *szMaterial, const char *szTexture);
	bool Init(C4MaterialMap &materials, C4TextureMap &textures);
};

class C4TextureMap
{
	inline static C4TextureMap *ActiveMap = nullptr;
	struct ActiveGuard
	{
		inline static ActiveGuard *Head = nullptr;
		C4TextureMap *Self;
		ActiveGuard *Prev{nullptr};
		ActiveGuard *Next{nullptr};
		explicit ActiveGuard(C4TextureMap *self) : Self(self), Prev(Head)
		{
			if (Prev) Prev->Next = this;
			Head = this;
			ActiveMap = self;
		}
		~ActiveGuard()
		{
			if (Next) Next->Prev = Prev;
			else { Head = Prev; ActiveMap = Prev ? Prev->Self : nullptr; }
			if (Prev) Prev->Next = Next;
		}
		ActiveGuard(const ActiveGuard &) = delete;
		ActiveGuard &operator=(const ActiveGuard &) = delete;
	};
	ActiveGuard Guard{this};
public:
	explicit C4TextureMap(C4MaterialMap &materials);
	~C4TextureMap();
	static C4TextureMap &Active() { assert(ActiveMap); return *ActiveMap; }
	[[nodiscard]] auto Activate() { return ActiveGuard(this); }
	static bool HasActive() { return ActiveMap != nullptr; }
protected:
	C4MaterialMap &materials;
	C4TexMapEntry Entry[C4M_MaxTexIndex];
	std::vector<int32_t> Order; // drawing order in map2landscape. Reflects order in MatMap.txt file.
	C4Texture *FirstTexture{nullptr};
	bool fOverloadMaterials{false};
	bool fOverloadTextures{false};
	bool fInitialized{false}; // Set after Init() - newly added entries initialized automatically
public:
	bool fEntriesAdded{false};
public:
	const C4TexMapEntry *GetEntry(int32_t iIndex) const { return Inside<int32_t>(iIndex, 0, C4M_MaxTexIndex-1) ? &Entry[iIndex] : nullptr; }
	void RemoveEntry(int32_t iIndex);
	void Clear();
	void StoreMapPalette(CStdPalette *, C4MaterialMap &rMaterials);
	static bool LoadFlags(C4Group &hGroup, const char *szEntryName, bool *pOverloadMaterials, bool *pOverloadTextures);
	int32_t LoadMap(C4Group &hGroup, const char *szEntryName, bool *pOverloadMaterials, bool *pOverloadTextures);
	int32_t Init();
	bool SaveMap(C4Group &hGroup, const char *szEntryName);
	int32_t LoadTextures(C4Group &hGroup, C4Group* OverloadFile=nullptr);
	bool HasTextures(C4Group &hGroup);
	const char *GetTexture(int32_t iIndex);
	void MoveIndex(uint8_t byOldIndex, uint8_t byNewIndex); // change index of texture
	int32_t GetIndex(const char *szMaterial, const char *szTexture, bool fAddIfNotExist=true, const char *szErrorIfFailed=nullptr);
	int32_t GetIndexMatTex(const char *szMaterialTexture, const char *szDefaultTexture = nullptr, bool fAddIfNotExist=true, const char *szErrorIfFailed=nullptr);
	C4Texture * GetTexture(const char *szTexture);
	bool CheckTexture(const char *szTexture); // return whether texture exists
	bool AddEntry(uint8_t byIndex, const char *szMaterial, const char *szTexture);
	bool AddTexture(const char *szTexture, std::shared_ptr<C4Surface> sfcSurface, std::optional<uint32_t> precomputed_avg_color = std::nullopt, C4DecodedImage *cached_pixels = nullptr, std::shared_ptr<const C4SharedPixels> shared_pixels = nullptr, int shared_wdt = 0, int shared_hgt = 0, uint64_t pixel_fingerprint = 0);
	void ClearCachedPixels();
	int32_t GetTextureIndex(const char *pTexName);
	uint8_t DefaultBkgMatTex(uint8_t fg) const;
protected:
	friend class C4Landscape;
};

#endif
