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

#include "C4Include.h"
#include "landscape/C4Texture.h"

#include "c4group/C4Components.h"
#include "c4group/C4Group.h"
#include "graphics/C4Draw.h"
#include "landscape/C4Landscape.h"
#include "lib/C4Random.h"
#include "lib/StdColors.h"

#include <unordered_map>

C4Texture::C4Texture()
{
	AvgColor = 0x00000000;
	Next=nullptr;
}

C4Texture::~C4Texture()
{
	Surface32.reset();
}

C4TexMapEntry::C4TexMapEntry()
		: iMaterialIndex(MNone)
{
}

void C4TexMapEntry::Clear()
{
	Material.clear(); Texture.clear();
	iMaterialIndex = MNone;
	pMaterial = nullptr;
	MatPattern.Clear();
}

bool C4TexMapEntry::Create(const char *szMaterial, const char *szTexture)
{
	// Clear previous data
	Clear();
	// Save names
	Material = szMaterial ? szMaterial : ""; Texture = szTexture ? szTexture : "";
	return true;
}

bool C4TexMapEntry::Init(C4MaterialMap &materials, C4TextureMap &textures)
{
	// Find material
	iMaterialIndex = materials.Get(Material.c_str());
	if (iMaterialIndex == MNone)
	{
		DebugLogF("Error initializing material %s-%s: Invalid material!", Material.c_str(), Texture.c_str());
		return false;
	}
	pMaterial = &materials.Map[iMaterialIndex];
	// Find texture
	std::string FirstTexture(TextUntil(Texture, '-'));
	C4Texture * sfcTexture = textures.GetTexture(FirstTexture.c_str());
	if (!sfcTexture)
	{
		DebugLogF("Error initializing material %s-%s: Invalid texture!", Material.c_str(), FirstTexture.c_str());
		Clear();
		return false;
	}
	// Get overlay properties
	int32_t iOverlayType=pMaterial->OverlayType;
	int32_t iZoom=0;
	if (iOverlayType & C4MatOv_Exact) iZoom=1;
	if (iOverlayType & C4MatOv_HugeZoom) iZoom=4;
	// Create pattern
	if (sfcTexture->Surface32)
	{
		if (sfcTexture->SharedCachedPixels && sfcTexture->SharedCachedPixels->Data && sfcTexture->SharedCachedWdt == sfcTexture->Surface32->Wdt && sfcTexture->SharedCachedHgt == sfcTexture->Surface32->Hgt)
			MatPattern.SetFromPixels(sfcTexture->Surface32.get(), iZoom, sfcTexture->SharedCachedPixels);
		else if (sfcTexture->CachedPixels.Pixels && sfcTexture->CachedPixels.Wdt == sfcTexture->Surface32->Wdt && sfcTexture->CachedPixels.Hgt == sfcTexture->Surface32->Hgt)
			MatPattern.SetFromPixels(sfcTexture->Surface32.get(), iZoom, nullptr, sfcTexture->CachedPixels.Pixels.get());
		else
			MatPattern.Set(sfcTexture->Surface32.get(), iZoom);
	}
	return true;
}

C4TextureMap::C4TextureMap(C4MaterialMap &materials) : materials(materials)
{
	Order.reserve(C4M_MaxTexIndex);
}

C4TextureMap::~C4TextureMap()
{
	Clear();
}

bool C4TextureMap::AddEntry(uint8_t byIndex, const char *szMaterial, const char *szTexture)
{
	// Security
	if (byIndex <= 0 || byIndex >= C4M_MaxTexIndex)
		return false;
	// Set entry and initialize
	Entry[byIndex].Create(szMaterial, szTexture);
	if (fInitialized)
	{
		if (!Entry[byIndex].Init(materials, *this))
		{
			// Clear entry if it could not be initialized
			Entry[byIndex].Clear();
			return false;
		}
		// Landscape must be notified (new valid pixel clr)
		C4Landscape::HandleTexMapUpdate(*this);
	}
	// Add last in order list
	Order.push_back(byIndex);
	return true;
}

bool C4TextureMap::AddTexture(const char *szTexture, std::shared_ptr<C4Surface> sfcSurfaceOwned, std::optional<uint32_t> precomputed_avg_color, C4DecodedImage *cached_pixels, std::shared_ptr<const C4SharedPixels> shared_pixels, int shared_wdt, int shared_hgt, uint64_t pixel_fingerprint)
{
	C4Texture *pTexture;
	if (!(pTexture=new C4Texture)) return false;
	C4Surface *sfcSurface = sfcSurfaceOwned.get();
	pTexture->Name = szTexture;
	pTexture->Surface32=std::move(sfcSurfaceOwned);
	if (cached_pixels) pTexture->CachedPixels = std::move(*cached_pixels);
	if (shared_pixels)
	{
		pTexture->SharedCachedPixels = std::move(shared_pixels);
		pTexture->SharedCachedWdt = shared_wdt;
		pTexture->SharedCachedHgt = shared_hgt;
	}
	pTexture->PixelFingerprint = pixel_fingerprint;
	pTexture->Next=FirstTexture;
	FirstTexture=pTexture;

	// Compute average texture color (prefer CPU-precomputed color to avoid glGetTexImage stall)
	if (precomputed_avg_color)
	{
		pTexture->SetAverageColor(*precomputed_avg_color);
	}
	else if(sfcSurface)
	{
		sfcSurface->Lock();
		uint64_t avg_c[4] = { 0, 0, 0, 0 };
		for(int32_t y = 0; y < sfcSurface->Hgt; ++y)
		{
			for(int32_t x = 0; x < sfcSurface->Wdt; ++x)
			{
				uint32_t c = sfcSurface->GetPixDw(x, y, false);
				avg_c[0] += c & 0xff;
				avg_c[1] += (c >> 8) & 0xff;
				avg_c[2] += (c >> 16) & 0xff;
				avg_c[3] += (c >> 24) & 0xff;
			}
		}
		sfcSurface->Unlock();

		double Size = static_cast<double>(sfcSurface->Wdt) * static_cast<double>(sfcSurface->Hgt);
		uint32_t c0 = static_cast<uint32_t>(avg_c[0] / Size + 0.5);
		uint32_t c1 = static_cast<uint32_t>(avg_c[1] / Size + 0.5);
		uint32_t c2 = static_cast<uint32_t>(avg_c[2] / Size + 0.5);
		uint32_t c3 = static_cast<uint32_t>(avg_c[3] / Size + 0.5);
		pTexture->SetAverageColor(c0 | (c1 << 8) | (c2 << 16) | (c3 << 24));
	}
	else
	{
		pTexture->SetAverageColor(0x00000000);
	}

	return true;
}

void C4TextureMap::ClearCachedPixels()
{
	for (C4Texture *pTex = FirstTexture; pTex; pTex = pTex->Next)
		pTex->ClearCachedPixels();
}

void C4TextureMap::Clear()
{
	for (int32_t i = 1; i < C4M_MaxTexIndex; i++)
		Entry[i].Clear();
	C4Texture *ctex,*next2;
	for (ctex=FirstTexture; ctex; ctex=next2)
	{
		next2=ctex->Next;
		delete ctex;
	}
	FirstTexture=nullptr;
	fInitialized = false;
	fEntriesAdded = false;
	fOverloadMaterials = false;
	fOverloadTextures = false;
	Order.clear();
	Order.reserve(C4M_MaxTexIndex);
}

bool C4TextureMap::LoadFlags(C4Group &hGroup, const char *szEntryName, bool *pOverloadMaterials, bool *pOverloadTextures)
{
	// Load the file
	std::optional<std::string> TexMap = hGroup.LoadEntryString(szEntryName);
	if (!TexMap)
		return false;
	// Reset flags
	if (pOverloadMaterials) *pOverloadMaterials = false;
	if (pOverloadTextures) *pOverloadTextures = false;
	// Check if there are flags in there
	for (const char *pPos = TexMap->c_str(); pPos && *pPos; pPos = SSearch(pPos + 1, "\n"))
	{
		// Go over newlines
		while (*pPos == '\r' || *pPos == '\n') pPos++;
		// Flag?
		if (pOverloadMaterials && SEqual2(pPos, "OverloadMaterials"))
			*pOverloadMaterials = true;
		if (pOverloadTextures && SEqual2(pPos, "OverloadTextures"))
			*pOverloadTextures = true;
	}
	// Done
	return true;
}

int32_t C4TextureMap::LoadMap(C4Group &hGroup, const char *szEntryName, bool *pOverloadMaterials, bool *pOverloadTextures)
{
	static std::regex line_terminator("\r?\n", static_cast<std::regex::flag_type>(std::regex_constants::optimize | std::regex_constants::ECMAScript));

	int32_t iTextures = 0;
	// Load text file into memory
	std::optional<std::string> Map = hGroup.LoadEntryString(szEntryName, true);
	if (!Map) return 0;

	const char *begin = Map->c_str();
	const char *end = begin + Map->size();

	size_t line = 1; // Counter for error messages
	for (auto it = std::cregex_token_iterator(begin, end, line_terminator, -1); it != std::cregex_token_iterator(); ++it, ++line)
	{
		if (it->compare("OverloadMaterials") == 0)
		{
			fOverloadMaterials = true;
			if (pOverloadMaterials)
				*pOverloadMaterials = true;
		}
		else if (it->compare("OverloadTextures") == 0)
		{
			fOverloadTextures = true;
			if (pOverloadTextures)
				*pOverloadTextures = true;
		}
		else if (it->length() == 0 || it->first[0] == '#' || std::all_of(it->first, it->second, &isspace))
		{
			// Skip empty lines, comments, and all-whitespace lines
			continue;
		}
		else
		{
			// This must be a texmap entry now
			std::string value;
			
			// Read index
			unsigned long index;
			try
			{
				size_t separator;
				index = std::stoul(it->str(), &separator, 10);
				if (index >= C4M_MaxTexIndex)
					throw std::out_of_range("Texture index out of range");
				value.assign(it->first + separator + 1, it->second);
			}
			catch (std::invalid_argument &)
			{
				DebugLogF("TexMap line %u: Texture index is not numeric", static_cast<unsigned>(line));
				continue;
			}
			catch (std::out_of_range &)
			{
				DebugLogF("TexMap line %u: Texture index is out of range", static_cast<unsigned>(line));
				continue;
			}

			// Split material/texture combination
			std::string::const_iterator separator = std::find(value.cbegin(), value.cend(), '-');
			if (separator == value.cend())
			{
				DebugLogF(R"(TexMap line %u: Texture name "%s" is invalid (missing "-"))", static_cast<unsigned>(line), value.c_str());
				continue;
			}

			std::string material(value.cbegin(), separator);
			std::string texture(separator + 1, value.cend());

			if (AddEntry(index, material.c_str(), texture.c_str()))
				++iTextures;
		}
	}

	// Return entry count
	fEntriesAdded=false;
	return iTextures;
}

int32_t C4TextureMap::Init()
{
	int32_t iRemoved = 0;
	// Initialize texture mappings
	int32_t i;
	for (i = 0; i < C4M_MaxTexIndex; i++)
		if (!Entry[i].isNull())
			if (!Entry[i].Init(materials, *this))
			{
				LogF("Error in TextureMap initialization at entry %d", (int) i);
				Entry[i].Clear();
				iRemoved++;
			}
	fInitialized = true;
	return iRemoved;
}

bool C4TextureMap::SaveMap(C4Group &hGroup, const char *szEntryName)
{
	// build file in memory
	std::string sTexMapFile;
	// add desc
	sTexMapFile += "# Automatically generated texture map\n";
	sTexMapFile += "# Contains material-texture-combinations added at runtime\n";
	// add overload-entries
	if (fOverloadMaterials) sTexMapFile += "# Import materials from global file as well\nOverloadMaterials\n";
	if (fOverloadTextures) sTexMapFile += "# Import textures from global file as well\nOverloadTextures\n";
	sTexMapFile += "\n";
	// add entries
	for (auto i : Order)
	{
		if (!Entry[i].isNull())
		{
			// compose line
			sTexMapFile += FormatString("%d=%s-%s\n", i, Entry[i].GetMaterialName(), Entry[i].GetTextureName());
		}
	}
	// create new buffer allocated with new [], because C4Group takes ownership of it
	size_t iBufSize = sTexMapFile.size();
	std::unique_ptr<uint8_t[]> pBuf(new uint8_t[iBufSize]);
	memcpy(pBuf.get(), sTexMapFile.data(), iBufSize);
	// add to group
	bool fSuccess = !!hGroup.Add(szEntryName, pBuf.get(), iBufSize, false, true);
	// on success, the group owns the buffer
	if (fSuccess) pBuf.release();
	// done
	return fSuccess;
}

int32_t C4TextureMap::LoadTextures(C4Group &hGroup, C4Group* OverloadFile)
{
	int32_t texnum=0;
	// overload: load from other file
	if (OverloadFile) texnum+=LoadTextures(*OverloadFile);

	std::string texname;
	size_t binlen;

	// Collect base textures in archive order and decode PNG/JPEG in parallel on worker threads,
	// computing average color on CPU pixels to avoid glGetTexImage readbacks.
	struct PendingTex
	{
		std::string filename;
		std::string key;
		bool is_parallel{false};
	};
	std::vector<PendingTex> pending;
	std::unique_ptr<C4ImagePreloader> owned_preloader;
	C4ImagePreloader *preloader = nullptr;
	if (C4ImagePreloader::CanPreload())
	{
		preloader = C4ImagePreloader::GetActive();
		if (!preloader)
		{
			owned_preloader = std::make_unique<C4ImagePreloader>();
			preloader = owned_preloader.get();
		}
	}
	const std::string group_full = hGroup.GetFullName();

	hGroup.ResetSearch();
	while (hGroup.FindNextEntry("*", &texname))
	{
		// check if it already exists in the map
		const char *base_filename = GetFilenameOnly(texname.c_str());
		if (GetTexture(base_filename)) continue;
		// skip shape textures for now. Will be added later after all base textures have been loaded
		if (WildcardMatch("*" C4CFN_MaterialShapeFiles, texname.c_str())) continue;
		const char *ext = GetExtension(texname.c_str());
		const bool is_png_or_jpg = SEqualNoCase(ext, "png") || SEqualNoCase(ext, "jpeg") || SEqualNoCase(ext, "jpg");
		if (is_png_or_jpg && preloader)
		{
			PendingTex pt;
			pt.filename = texname;
			pt.key = C4ImagePreloader::MakeKey(group_full, texname.c_str());
			pt.is_parallel = true;
			pending.push_back(std::move(pt));
		}
		else if (is_png_or_jpg || SEqualNoCase(ext, "bmp"))
		{
			PendingTex pt;
			pt.filename = texname;
			pending.push_back(std::move(pt));
		}
	}

	if (preloader)
	{
		if (!hGroup.IsPacked())
		{
			// Only scan the directory if not already pre-warmed in C4MaterialTextureCache
			if (!C4MaterialTextureCache::HasPrewarmedDir(group_full.c_str()))
				preloader->EnqueueDirectoryTree(group_full.c_str());
		}
		else
		{
			// Single sequential forward read of packed group entries into parallel decode queue
			for (const auto &pt : pending)
			{
				if (!pt.is_parallel) continue;
				StdBuf buf;
				if (hGroup.LoadEntry(pt.filename.c_str(), &buf))
				{
					preloader->EnqueueMemory(pt.key, std::move(buf), GetExtension(pt.filename.c_str()));
				}
			}
		}
	}

	const bool allow_mat_cache = !hGroup.IsPacked() && C4MaterialTextureCache::IsTrackedDir(group_full.c_str());

	for (const auto &pt : pending)
	{
		const char *base_filename = GetFilenameOnly(pt.filename.c_str());
		if (GetTexture(base_filename)) continue;
		bool loaded_parallel = false;
		if (pt.is_parallel && allow_mat_cache)
		{
			C4CachedMaterialTexture cached;
			if (C4MaterialTextureCache::TryGet(pt.key, cached))
			{
				if (!cached.Surface && cached.Pixels && cached.Pixels->Data)
				{
					auto sfc = std::make_shared<C4Surface>();
					if (sfc->CreateFromPixels(cached.Wdt, cached.Hgt, C4SF_MipMap, cached.Pixels->Data.get()))
					{
						cached.Surface = std::move(sfc);
						C4MaterialTextureCache::Store(pt.key, cached);
					}
				}
				if (cached.Surface)
				{
					std::string name(TextUntil(pt.filename, '.'));
					if (AddTexture(name.c_str(), cached.Surface, cached.AvgColor, nullptr, cached.Pixels, cached.Wdt, cached.Hgt, cached.Fingerprint))
						texnum++;
					loaded_parallel = true;
				}
			}
		}
		if (!loaded_parallel && pt.is_parallel && preloader)
		{
			auto ctex = std::make_shared<C4Surface>();
			C4DecodedImage decoded;
			if (preloader->Take(pt.key, decoded) && ctex->CreateFromPixels(decoded.Wdt, decoded.Hgt, C4SF_MipMap, decoded.Pixels.get()))
			{
				uint32_t avg = decoded.ComputeAverageColor();
				uint64_t fp = decoded.ComputePixelFingerprint();
				std::string name(TextUntil(pt.filename, '.'));
				std::string full_path;
				uint64_t file_size = 0;
				int64_t file_mtime = 0;
				bool have_stamp = false;
				if (allow_mat_cache)
				{
					full_path = group_full;
					AppendBackslash(full_path);
					full_path += pt.filename;
					have_stamp = C4MaterialTextureCache::GetFileStamp(full_path.c_str(), file_size, file_mtime);
				}
				if (allow_mat_cache && have_stamp)
				{
					C4CachedMaterialTexture cached;
					cached.Wdt = decoded.Wdt;
					cached.Hgt = decoded.Hgt;
					cached.AvgColor = avg;
					cached.Fingerprint = fp;
					cached.SourcePath = std::move(full_path);
					cached.FileSize = file_size;
					cached.FileMtime = file_mtime;
					auto shared_pixels = std::make_shared<C4SharedPixels>();
					shared_pixels->Data = std::move(decoded.Pixels);
					cached.Pixels = std::move(shared_pixels);
					cached.Surface = ctex;
					C4MaterialTextureCache::Store(pt.key, cached);
					if (AddTexture(name.c_str(), std::move(ctex), avg, nullptr, cached.Pixels, cached.Wdt, cached.Hgt, fp)) texnum++;
				}
				else
				{
					if (AddTexture(name.c_str(), std::move(ctex), avg, &decoded, nullptr, 0, 0, fp)) texnum++;
				}
				loaded_parallel = true;
			}
		}
		if (!loaded_parallel)
		{
			auto ctex = std::make_shared<C4Surface>();
			if (hGroup.AccessEntry(pt.filename.c_str()) && ctex->Read(hGroup, GetExtension(pt.filename.c_str()), C4SF_MipMap))
			{
				std::string name(TextUntil(pt.filename, '.'));
				if (AddTexture(name.c_str(), std::move(ctex))) texnum++;
			}
		}
	}

	// Load texture shapes (cached across rounds for tracked base Material.ocg, validated by size+mtime)
	struct CachedShapeEntry
	{
		std::shared_ptr<C4TextureShape> shape;
		uint64_t file_size{0};
		int64_t file_mtime{0};
	};
	static std::unordered_map<std::string, CachedShapeEntry> s_shape_cache;
	if (!C4MaterialTextureCache::IsEnabled() && !s_shape_cache.empty())
		s_shape_cache.clear();
	hGroup.ResetSearch();
	while (hGroup.FindNextEntry("*" C4CFN_MaterialShapeFiles, &texname, &binlen))
	{
		// get associated texture
		std::string texname4shape(texname);
		texname4shape.resize(texname4shape.size() - std::strlen(C4CFN_MaterialShapeFiles));
		C4Texture *base_tex = GetTexture(texname4shape.c_str());
		if (!base_tex || !base_tex->Surface32)
		{
			LogF("ERROR: Texture shape %s not loaded because associated texture (%s) not found or invalid.", hGroup.GetFullName().c_str(), texname4shape.c_str());
			continue;
		}
		const int32_t scaler_zoom = 4;
		const int32_t target_w = base_tex->Surface32->Wdt / scaler_zoom;
		const int32_t target_h = base_tex->Surface32->Hgt / scaler_zoom;
		std::string shape_key;
		uint64_t shape_size = 0;
		int64_t shape_mtime = 0;
		bool have_shape_stamp = false;
		if (allow_mat_cache)
		{
			std::string shape_full = group_full;
			AppendBackslash(shape_full);
			shape_full += texname;
			have_shape_stamp = C4MaterialTextureCache::GetFileStamp(shape_full.c_str(), shape_size, shape_mtime);
			if (have_shape_stamp)
			{
				shape_key = FormatString("%s|%dx%d", C4ImagePreloader::MakeKey(group_full, texname.c_str()).c_str(), target_w, target_h);
				auto it = s_shape_cache.find(shape_key);
				if (it != s_shape_cache.end())
				{
					if (it->second.file_size == shape_size && it->second.file_mtime == shape_mtime)
					{
						base_tex->SetMaterialShape(it->second.shape);
						continue;
					}
					s_shape_cache.erase(it);
				}
			}
		}
		auto shape = std::make_shared<C4TextureShape>();
		if (!shape->Load(hGroup, texname.c_str(), target_w, target_h))
		{
			LogF("Error loading texture shape %s.", hGroup.GetFullName().c_str());
			continue;
		}
		if (allow_mat_cache && have_shape_stamp && s_shape_cache.size() < 128)
			s_shape_cache.emplace(std::move(shape_key), CachedShapeEntry{shape, shape_size, shape_mtime});
		base_tex->SetMaterialShape(std::move(shape));
	}

	return texnum;
}

bool C4TextureMap::HasTextures(C4Group &hGroup)
{
	return hGroup.EntryCount(C4CFN_PNGFiles) || hGroup.EntryCount(C4CFN_BitmapFiles);
}

void C4TextureMap::MoveIndex(uint8_t byOldIndex, uint8_t byNewIndex)
{
	if (byNewIndex == byOldIndex) return;
	Entry[byNewIndex] = Entry[byOldIndex];
	Entry[byOldIndex].Clear();
	auto old_entry = std::find_if(Order.begin(), Order.end(),
		[byOldIndex](const int32_t &entry) { return entry == byOldIndex; });
	if (old_entry != Order.end()) *old_entry = byNewIndex;
	fEntriesAdded = true;
}

int32_t C4TextureMap::GetIndex(const char *szMaterial, const char *szTexture, bool fAddIfNotExist, const char *szErrorIfFailed)
{
	uint8_t byIndex;
	// Find existing
	for (byIndex = 1; byIndex < C4M_MaxTexIndex; byIndex++)
		if (!Entry[byIndex].isNull())
			if (SEqualNoCase(Entry[byIndex].GetMaterialName(), szMaterial))
				if (!szTexture || SEqualNoCase(Entry[byIndex].GetTextureName(), szTexture))
					return byIndex;
	// Add new entry
	if (fAddIfNotExist)
		for (byIndex=1; byIndex<C4M_MaxTexIndex; byIndex++)
			if (Entry[byIndex].isNull())
			{
				if (AddEntry(byIndex, szMaterial, szTexture))
				{
					fEntriesAdded=true;
					return byIndex;
				}
				if (szErrorIfFailed) DebugLogF("Error getting MatTex %s-%s for %s from TextureMap: Init failed.", szMaterial, szTexture, szErrorIfFailed);
				return 0;
			}
	// Else, fail
	if (szErrorIfFailed) DebugLogF("Error getting MatTex %s-%s for %s from TextureMap: %s.", szMaterial, szTexture, szErrorIfFailed, fAddIfNotExist ? "Map is full!" : "Entry not found.");
	return 0;
}

int32_t C4TextureMap::GetIndexMatTex(const char *szMaterialTexture, const char *szDefaultTexture, bool fAddIfNotExist, const char *szErrorIfFailed)
{
	// split material/texture pair
	std::string Material(TextUntil(szMaterialTexture, '-'));
	const char *szTexture = std::strchr(szMaterialTexture, '-');
	if (szTexture) ++szTexture;
	// texture not given or invalid?
	int32_t iMatTex = 0;
	if (szTexture)
		if ((iMatTex = GetIndex(Material.c_str(), szTexture, fAddIfNotExist)))
			return iMatTex;
	if (szDefaultTexture)
		if ((iMatTex = GetIndex(Material.c_str(), szDefaultTexture, fAddIfNotExist)))
			return iMatTex;
	// search material
	long iMaterial = materials.Get(szMaterialTexture);
	if (iMaterial == MNone)
	{
		if (szErrorIfFailed) DebugLogF("Error getting MatTex for %s: Invalid material", szErrorIfFailed);
		return 0;
	}
	// return default map entry
	return materials.Map[iMaterial].DefaultMatTex;
}

C4Texture * C4TextureMap::GetTexture(const char *szTexture)
{
	C4Texture *pTexture;
	for (pTexture=FirstTexture; pTexture; pTexture=pTexture->Next)
		if (szTexture && EqualsNoCase(pTexture->Name,szTexture))
			return pTexture;
	return nullptr;
}

int32_t C4TextureMap::GetTextureIndex(const char *szName)
{
	C4Texture *pTexture;
	int32_t i=0;
	for (pTexture=FirstTexture; pTexture; pTexture=pTexture->Next, i++)
		if (szName && EqualsNoCase(pTexture->Name,szName))
			return i;
	return -1;
}

bool C4TextureMap::CheckTexture(const char *szTexture)
{
	C4Texture *pTexture;
	for (pTexture=FirstTexture; pTexture; pTexture=pTexture->Next)
		if (szTexture && EqualsNoCase(pTexture->Name,szTexture))
			return true;
	return false;
}

const char* C4TextureMap::GetTexture(int32_t iIndex)
{
	C4Texture *pTexture;
	int32_t cindex;
	for (pTexture=FirstTexture,cindex=0; pTexture; pTexture=pTexture->Next,cindex++)
		if (cindex==iIndex)
			return pTexture->Name.c_str();
	return nullptr;
}

uint8_t C4TextureMap::DefaultBkgMatTex(uint8_t fg) const
{
	// For the given foreground index, find the default background index
	// If fg is semisolid, this is tunnel.
	// Otherwise it is fg itself, so that tunnel and background bricks
	// stay the way they are.
	int32_t iTex = PixCol2Tex(fg);
	if (!iTex) return fg; // sky

	// Get material-texture mapping
	const C4TexMapEntry *pTex = GetEntry(iTex);
	// Texmap entry does not exist
	if(!pTex || !pTex->GetMaterial()) return fg;

	if(DensitySemiSolid(pTex->GetMaterial()->Density))
		return materials.System.tunnelPixel;

	return fg;

}

void C4TextureMap::RemoveEntry(int32_t iIndex)
{
	// remove entry from table and order vector
	if (Inside<int32_t>(iIndex, 1, C4M_MaxTexIndex - 1))
	{
		Entry[iIndex].Clear();
		auto last_entry = std::remove_if(Order.begin(), Order.end(),
			[iIndex](const int32_t &entry) { return entry == iIndex; });
		Order.erase(last_entry, Order.end());
	}
}

void C4TextureMap::StoreMapPalette(CStdPalette *Palette, C4MaterialMap &rMaterial)
{
	// Sky color
	Palette->Colors[0] = C4RGB(192, 196, 252);
	// Material colors by texture map entries
	bool fSet[C4M_MaxTexIndex];
	ZeroMem(&fSet, sizeof (fSet));
	int32_t i;
	for (i = 1; i < C4M_MaxTexIndex; i++)
	{
		// Find material
		uint32_t dwPix;
		auto texture = GetTexture(Entry[i].GetTextureName());
		if (texture)
			dwPix = texture->GetAverageColor();
		else
			dwPix = Entry[i].GetPattern().PatternClr(0, 0);
		Palette->Colors[i] = dwPix;
		fSet[i] = true;
	}
	// Crosscheck colors, change equal palette entries
	for (i = 0; i < C4M_MaxTexIndex; i++) if (fSet[i])
			for (;;)
			{
				// search equal entry
				int32_t j = 0;
				for (; j < i; j++)
					if (fSet[j] && Palette->Colors[i] == Palette->Colors[j])
							break;
				// not found? ok then
				if (j >= i) break;
				// change randomly
				Palette->Colors[i] = C4RGB(
					UnsyncedRandom(2) ? GetRedValue(Palette->Colors[i]) + 3 : GetRedValue(Palette->Colors[i]) - 3,
					UnsyncedRandom(2) ? GetGreenValue(Palette->Colors[i]) + 3 : GetGreenValue(Palette->Colors[i]) - 3,
					UnsyncedRandom(2) ? GetBlueValue(Palette->Colors[i]) + 3 : GetBlueValue(Palette->Colors[i]) - 3);
			}
}

