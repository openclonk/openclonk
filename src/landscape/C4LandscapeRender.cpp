/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2011-2016, The OpenClonk Team and contributors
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
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "C4ForbidLibraryCompilation.h"
#include "landscape/C4LandscapeRender.h"
#include "landscape/C4MapScript.h"

#include "c4group/C4Components.h"
#include "c4group/C4GroupSet.h"
#include "graphics/C4DrawGL.h"
#include "landscape/C4Landscape.h"
#ifdef OC_PLATFORM_WEB
#include "landscape/C4SolidMask.h"
#endif
#include "landscape/C4Texture.h"
#include "landscape/fow/C4FoWRegion.h"
#include "lib/StdColors.h"

#ifndef USE_CONSOLE

// Automatically reload shaders when changed at runtime?
#define AUTO_RELOAD_SHADERS

#ifdef _DEBUG

// Generate seperator textures into 3D texture so we can make sure that
// we are addressing textures using the right coordinates
#define DEBUG_SEPERATOR_TEXTURES

// Replace all textures by solid colors
//#define DEBUG_SOLID_COLOR_TEXTURES

#endif

// How much to look into each direction for bias
const int C4LR_BiasDistanceX = 7;
const int C4LR_BiasDistanceY = 7;

// Name used for the seperator texture
const char *const SEPERATOR_TEXTURE = "--SEP--";

namespace
{
	struct CachedLandscapeMatTexArray
	{
		std::string Key;
		GLuint Handle{0};
	};
	CachedLandscapeMatTexArray g_cached_mat_tex_array;
}

void C4LandscapeRenderGL::ClearMaterialTextureCache()
{
	if (g_cached_mat_tex_array.Handle)
	{
		glDeleteTextures(1, &g_cached_mat_tex_array.Handle);
		g_cached_mat_tex_array.Handle = 0;
	}
	g_cached_mat_tex_array.Key.clear();
}

C4LandscapeRenderGL::C4LandscapeRenderGL()
{
	hMaterialTexture = matMapTexture = 0;
	hVBO = 0;
	hVAOIDNoLight = 0;
	hVAOIDLight = 0;
}

C4LandscapeRenderGL::~C4LandscapeRenderGL()
{
	Clear();
}

bool C4LandscapeRenderGL::Init(int32_t iWidth, int32_t iHeight, C4TextureMap *pTexs, C4GroupSet *pGraphics)
{
	Clear();

	// Safe info
	this->iWidth = iWidth;
	this->iHeight = iHeight;
	this->pTexs = pTexs;

	// Start timer
	this->TimerStart = std::chrono::steady_clock::now();

	// Allocate landscape textures
	if (!InitLandscapeTexture())
	{
		LogFatal("[!] Could not initialize landscape texture!");
		return false;
	}

	// Build texture, er, texture
	if (!InitMaterialTexture(pTexs))
	{
		LogFatal("[!] Could not initialize landscape textures for rendering!");
		return false;
	}
	
	// Load sclaer
	if (!LoadScaler(pGraphics))
	{
		LogFatal("[!] Could not load scaler!");
		return false;
	}

	// Load shader
	if (!LoadShaders(pGraphics))
	{
		LogFatal("[!] Could not initialize landscape shader!");
		return false;
	}

	if (!InitVBO())
	{
		LogFatal("[!] Could not initialize landscape VBO!");
		return false;
	}

	return true;
}

bool C4LandscapeRenderGL::ReInit(int32_t iWidth, int32_t iHeight)
{
	// Safe info
	this->iWidth = iWidth;
	this->iHeight = iHeight;

	ClearLandscapeTexture();

	// Allocate new landscape textures
	if (!InitLandscapeTexture())
	{
		LogFatal("[!] Could not initialize landscape texture!");
		return false;
	}
	return true;
}

void C4LandscapeRenderGL::Clear()
{
	ClearShaders();

	ClearLandscapeTexture();
	if (hMaterialTexture && !bMaterialTextureCached) glDeleteTextures(1, &hMaterialTexture);
	hMaterialTexture = 0;
	bMaterialTextureCached = false;
	if (matMapTexture) glDeleteTextures(1, &matMapTexture);
	matMapTexture = 0;

	if (hVBO != 0)
	{
		glDeleteBuffers(1, &hVBO);
		hVBO = 0;
	}

	if (hVAOIDLight != 0)
	{
		C4Application::Instance().pGL->FreeVAOID(hVAOIDLight);
		hVAOIDLight = 0;
	}

	if (hVAOIDNoLight != 0)
	{
		C4Application::Instance().pGL->FreeVAOID(hVAOIDNoLight);
		hVAOIDNoLight = 0;
	}
}

#ifdef OC_PLATFORM_WEB
namespace
{
// The scaler can sample up to three pixels away, plus a linear-filter tap.
constexpr int MetadataHalo = 4;
constexpr int MetadataTileSize = 512;
constexpr size_t MetadataCacheLimit = 64 * 1024 * 1024;

size_t MetadataBytes(const C4Rect &rect)
{
	return static_cast<size_t>(rect.Wdt) * rect.Hgt * C4LR_SurfaceCount * C4LR_BytesPerSurface;
}

class ScopedTerrainMaskRemoval
{
	const C4Rect rect;

public:
	explicit ScopedTerrainMaskRemoval(const C4Rect &rect) : rect(rect)
	{
		C4SolidMask::RemoveSolidMasks(rect);
	}
	~ScopedTerrainMaskRemoval()
	{
		C4SolidMask::PutSolidMasks(rect);
	}
};
}
#endif

void C4LandscapeRenderGL::ClearLandscapeTexture()
{
#ifdef OC_PLATFORM_WEB
	metadataTiles.clear();
	metadataCacheBytes = 0;
	metadataSource = nullptr;
#else
	surfaces = {};
#endif
}

bool C4LandscapeRenderGL::InitLandscapeTexture()
{
#ifdef OC_PLATFORM_WEB
	int limit = C4Application::Instance().pDraw->MaxTexSize;
#ifdef OC_WEB_LANDSCAPE_TEXTURE_CAP
	// Allow integration tests to exercise the large-landscape path on a high-capability GPU.
	limit = std::min(limit, static_cast<int>(OC_WEB_LANDSCAPE_TEXTURE_CAP));
#endif
	metadataTileSize = std::min(MetadataTileSize, limit - 2 * MetadataHalo);
	if (metadataTileSize <= 0)
	{
		LogF("  gl: Landscape texture limit %d is too small for tile borders", limit);
		return false;
	}
	LogF("  gl: Terrain metadata for %dx%d uses %d-pixel tiles, %d-pixel borders, %zu MiB cache limit",
	     iWidth, iHeight, metadataTileSize, MetadataHalo, MetadataCacheLimit / (1024 * 1024));
	return true;
#else
	// Keep exact pixel dimensions so the world edge matches the texture edge.
	return CreateMetadataSurfaces(surfaces, iWidth, iHeight);
#endif
}

bool C4LandscapeRenderGL::CreateMetadataSurfaces(MetadataSurfaces &target, int width, int height, int flags)
{
	for (auto &surface : target)
	{
		surface = std::make_unique<C4Surface>();
		if (!surface->Create(width, height, flags))
			return false;
	}
	return true;
}

#ifdef OC_PLATFORM_WEB
C4LandscapeRenderGL::MetadataTile *C4LandscapeRenderGL::GetMetadataTile(int x, int y)
{
	C4Rect textureRect(x, y, std::min(metadataTileSize, iWidth - x), std::min(metadataTileSize, iHeight - y));
	textureRect.Enlarge(MetadataHalo);
	// Filtering and scaler lookups need the opposite edge in the tile border.
	const int borderX = metadataSource->XAxis.period ? MetadataHalo : 0;
	const int borderY = metadataSource->YAxis.period ? MetadataHalo : 0;
	textureRect.Intersect(C4Rect(-borderX, -borderY, iWidth + 2 * borderX, iHeight + 2 * borderY));

	auto it = std::find_if(metadataTiles.begin(), metadataTiles.end(), [&](const MetadataTile &tile)
	{
		return tile.textureRect == textureRect;
	});
	if (it != metadataTiles.end())
		metadataTiles.splice(metadataTiles.begin(), metadataTiles, it);
	else
	{
		const size_t bytes = MetadataBytes(textureRect);
		while (!metadataTiles.empty() && metadataCacheBytes + bytes > MetadataCacheLimit)
		{
			metadataCacheBytes -= MetadataBytes(metadataTiles.back().textureRect);
			metadataTiles.pop_back();
		}
		MetadataTile tile;
		tile.textureRect = tile.dirty = textureRect;
		if (!CreateMetadataSurfaces(tile.surfaces, textureRect.Wdt, textureRect.Hgt, C4SF_Streamed))
			return nullptr;
		metadataTiles.push_front(std::move(tile));
		metadataCacheBytes += bytes;
	}

	MetadataTile &tile = metadataTiles.front();
	if (tile.dirty.Wdt && tile.dirty.Hgt)
	{
		// The live landscape contains vehicle collision masks. Read the real
		// terrain throughout the metadata region and its bias neighborhood.
		ScopedTerrainMaskRemoval masks(GetAffectedRect(tile.dirty));
		if (!UpdateMetadata(tile.dirty, metadataSource, tile.surfaces, tile.textureRect))
			return nullptr;
		tile.dirty.Default();
	}
	return &tile;
}
#endif

bool C4LandscapeRenderGL::InitMaterialTexture(C4TextureMap *pTexs)
{

	// Populate our map with all needed textures
	MaterialTextureMap.emplace_back("");
	AddTexturesFromMap(pTexs);

	// Determine depth to use
	iMaterialTextureDepth = 2*MaterialTextureMap.size();
	int32_t iNormalDepth = iMaterialTextureDepth / 2;

	// Find the largest texture
	C4Texture *pTex; C4Surface *pRefSfc = nullptr;
	for(int iTexIx = 0; (pTex = pTexs->GetTexture(pTexs->GetTexture(iTexIx))); iTexIx++)
		if(C4Surface *pSfc = pTex->Surface32.get())
			if (!pRefSfc || pRefSfc->Wdt < pSfc->Wdt || pRefSfc->Hgt < pSfc->Hgt)
				pRefSfc = pSfc;
	if(!pRefSfc)
		return false;

	// Get size for our textures. We might be limited by hardware
	int iTexWdt = pRefSfc->Wdt, iTexHgt = pRefSfc->Hgt;
	GLint iMaxTexSize, iMaxTexLayers;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &iMaxTexSize);
	glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &iMaxTexLayers);
#ifdef OC_PLATFORM_WEB
	// Downsample large material packs without changing their world-space repeat.
	const int MaxMaterialDimension = 512;
	iMaterialWidth = iTexWdt;
	iMaterialHeight = iTexHgt;
	iTexWdt = std::min(iTexWdt, MaxMaterialDimension);
	iTexHgt = std::min(iTexHgt, MaxMaterialDimension);
	if (iTexWdt > iMaxTexSize || iTexHgt > iMaxTexSize)
	{
		LogF("  gl: Material texture array needs %dx%d per layer (texture limit %d)", iTexWdt, iTexHgt, iMaxTexSize);
		return false;
	}
#else
	if (iTexWdt > iMaxTexSize || iTexHgt > iMaxTexSize)
	{
		iTexWdt = std::min(iTexWdt, iMaxTexSize);
		iTexHgt = std::min(iTexHgt, iMaxTexSize);
		LogF("   gl: Material textures too large, GPU only supports %dx%d! Cropping might occur!", iMaxTexSize, iMaxTexSize);
	}
	iMaterialWidth = iTexWdt;
	iMaterialHeight = iTexHgt;
#endif
	if (iMaterialTextureDepth > iMaxTexLayers)
	{
		LogF("  gl: Material texture array needs %d layers (array-layer limit %d)", iMaterialTextureDepth, iMaxTexLayers);
		return false;
	}

	// Check persistent GL_TEXTURE_2D_ARRAY cache across rounds (keyed by exact ordered slot fingerprints).
	bool can_cache_array = true;
	std::string array_cache_key;
#if !defined(DEBUG_SOLID_COLOR_TEXTURES) && !defined(OC_PLATFORM_WEB)
	array_cache_key.reserve(2048);
	array_cache_key += FormatString("%d|%d|%d|", iTexWdt, iTexHgt, iMaterialTextureDepth);
	for (int i = 0; i < iMaterialTextureDepth; i++)
	{
		std::string Texture;
		bool fNormal = i >= iNormalDepth;
		if (i < int32_t(MaterialTextureMap.size()))
			Texture = MaterialTextureMap[i];
		else if (fNormal && i < iNormalDepth + int32_t(MaterialTextureMap.size()))
			Texture = FormatString("%s_NRM", MaterialTextureMap[i - iNormalDepth].c_str());
		C4Texture *pSlotTex = pTexs->GetTexture(Texture.c_str());
		C4Surface *pSlotSfc = pSlotTex ? pSlotTex->Surface32.get() : nullptr;
		if (pSlotTex && pSlotSfc)
		{
			if (pSlotTex->PixelFingerprint == 0)
			{
				can_cache_array = false;
				break;
			}
			array_cache_key += FormatString("%s:%llx:%dx%d;", Texture.c_str(),
				static_cast<unsigned long long>(pSlotTex->PixelFingerprint), pSlotSfc->Wdt, pSlotSfc->Hgt);
		}
		else if (Texture == SEPERATOR_TEXTURE)
		{
			array_cache_key += "SEP;";
		}
		else
		{
			array_cache_key += fNormal ? "N;" : "E;";
		}
	}
	auto initMatMapTexture = [&]()
	{
		glGenTextures(1, &matMapTexture);
		glBindTexture(GL_TEXTURE_2D, matMapTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2 * 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	};

	if (can_cache_array && g_cached_mat_tex_array.Handle != 0 && g_cached_mat_tex_array.Key == array_cache_key)
	{
		while (glGetError()) {}
		initMatMapTexture();
		hMaterialTexture = g_cached_mat_tex_array.Handle;
		bMaterialTextureCached = true;
		pTexs->ClearCachedPixels();
		const int iSizeSum = iTexWdt * iTexHgt * iMaterialTextureDepth * C4Draw::COLOR_DEPTH_BYTES;
		LogF("  gl: Texturing uses %d slots at %dx%d (%d MB total)",
			static_cast<int>(MaterialTextureMap.size()),
			iMaterialWidth, iMaterialHeight,
			iSizeSum / 1000000);
		return true;
	}
#else
	can_cache_array = false;
#endif

	glGenTextures(1, &matMapTexture);
	glBindTexture(GL_TEXTURE_2D, matMapTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2 * 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glGenTextures(1, &hMaterialTexture);
	glBindTexture(GL_TEXTURE_2D_ARRAY, hMaterialTexture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);

	const size_t layerPixels = static_cast<size_t>(iTexWdt) * iTexHgt;
	const size_t baseBytes = layerPixels * iMaterialTextureDepth * sizeof(uint32_t);
	size_t textureBytes = baseBytes;
	for (int width = iTexWdt, height = iTexHgt; width > 1 || height > 1; )
	{
		width = std::max(1, width / 2);
		height = std::max(1, height / 2);
		textureBytes += static_cast<size_t>(width) * height * iMaterialTextureDepth * sizeof(uint32_t);
	}
	glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, iTexWdt, iTexHgt, iMaterialTextureDepth, 0,
	             GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	if (const GLenum error = glGetError())
	{
		LogF("  gl: Could not allocate %dx%dx%d RGBA8 material array (GL error 0x%x)",
		     iTexWdt, iTexHgt, iMaterialTextureDepth, error);
		return false;
	}
	std::vector<uint8_t> layer(layerPixels * 4);
	for (int i = 0; i < iMaterialTextureDepth; i++)
	{
		std::string Texture;
		const bool normal = i >= iNormalDepth;
		if (i < int32_t(MaterialTextureMap.size()))
			Texture = MaterialTextureMap[i];
		else if (normal && i < iNormalDepth + int32_t(MaterialTextureMap.size()))
			Texture = FormatString("%s_NRM", MaterialTextureMap[i - iNormalDepth].c_str());

		C4Texture *sourceTexture = pTexs->GetTexture(Texture.c_str());
		C4Surface *source = sourceTexture ? sourceTexture->Surface32.get() : nullptr;

		const uint32_t *cached_src = nullptr;
		if (source)
		{
			if (iMaterialWidth % source->Wdt != 0 || iMaterialHeight % source->Hgt != 0)
				LogF("  gl: texture %s size mismatch (%dx%d vs %dx%d)!", Texture.c_str(),
				     source->Wdt, source->Hgt, iMaterialWidth, iMaterialHeight);
			if (sourceTexture->CachedPixels.Pixels && sourceTexture->CachedPixels.Wdt == source->Wdt && sourceTexture->CachedPixels.Hgt == source->Hgt)
				cached_src = sourceTexture->CachedPixels.Pixels.get();
			else if (sourceTexture->SharedCachedPixels && sourceTexture->SharedCachedPixels->Data && sourceTexture->SharedCachedWdt == source->Wdt && sourceTexture->SharedCachedHgt == source->Hgt)
				cached_src = sourceTexture->SharedCachedPixels->Data.get();
			if (!cached_src && !source->Lock()) return false;
		}
		const bool separator = (Texture == SEPERATOR_TEXTURE);
		const uint32_t fallback = normal ? RGBA(127, 127, 255, 255) : 0;
		for (int y = 0; y < iTexHgt; ++y)
			for (int x = 0; x < iTexWdt; ++x)
			{
				uint32_t pixel = fallback;
				if (source)
				{
#ifdef DEBUG_SOLID_COLOR_TEXTURES
					pixel = RGBA(i & 48, (i & 3) * 16, (i & 12) * 4, 255);
#else
					const int sx = (x * iMaterialWidth / iTexWdt) % source->Wdt;
					const int sy = (y * iMaterialHeight / iTexHgt) % source->Hgt;
					pixel = cached_src ? cached_src[static_cast<size_t>(sy) * source->Wdt + sx]
					                   : source->GetPixDw(sx, sy, false);
#endif
				}
				else if (separator)
					pixel = (x + y) % 32 < 16 ? RGBA(255, 0, 0, 255) : RGBA(0, 255, 255, 255);

				const size_t offset = static_cast<size_t>(y) * iTexWdt + x;
				C4GLWriteRGBA8(layer.data() + offset * 4, pixel);
			}
		if (source)
		{
			if (cached_src)
				sourceTexture->ClearCachedPixels();
			else
				source->Unlock();
		}
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, i, iTexWdt, iTexHgt, 1,
		                GL_RGBA, GL_UNSIGNED_BYTE, layer.data());
		if (const GLenum error = glGetError())
		{
			LogF("  gl: Could not upload material array layer %d (%s, GL error 0x%x)",
			     i, !Texture.empty() ? Texture.c_str() : "<empty>", error);
			return false;
		}
	}

	pTexs->ClearCachedPixels();
	glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
	if (const GLenum error = glGetError())
	{
		LogF("  gl: Could not create material array mipmaps (GL error 0x%x)", error);
		return false;
	}

	if (can_cache_array)
	{
		if (g_cached_mat_tex_array.Handle)
			glDeleteTextures(1, &g_cached_mat_tex_array.Handle);
		g_cached_mat_tex_array.Handle = hMaterialTexture;
		g_cached_mat_tex_array.Key = std::move(array_cache_key);
		bMaterialTextureCached = true;
	}

	LogF("  gl: Texturing uses %d slots at %dx%d (%zu MiB base, %zu MiB with mipmaps)",
	     static_cast<int>(MaterialTextureMap.size()), iTexWdt, iTexHgt,
	     baseBytes / (1024 * 1024), textureBytes / (1024 * 1024));
	return true;
}

C4Rect C4LandscapeRenderGL::GetAffectedRect(C4Rect Rect)
{
	Rect.Enlarge(C4LR_BiasDistanceX, C4LR_BiasDistanceY);
	return Rect;
}

void C4LandscapeRenderGL::Update(C4Rect To, C4Landscape *pSource)
{
	To.Intersect(C4Rect(0, 0, iWidth, iHeight));
	if (To.Wdt <= 0 || To.Hgt <= 0) return;

#ifdef OC_PLATFORM_WEB
	metadataSource = pSource;
	// A changed source pixel can alter the bias up to seven pixels away.
	// Intersect each texture's border as well as its visible core.
	To = GetAffectedRect(To);
	for (auto &tile : metadataTiles)
	{
		const auto &rect = tile.textureRect;
		pSource->ForEachImage(rect.x, rect.y, rect.Wdt, rect.Hgt,
		                      To.x, To.y, To.x + To.Wdt, To.y + To.Hgt, [&](int dx, int dy)
		{
			C4Rect dirty(To.x + dx, To.y + dy, To.Wdt, To.Hgt);
			dirty.Intersect(rect);
			if (dirty.Wdt && dirty.Hgt)
				tile.dirty.Add(dirty);
		});
	}
#else
	UpdateMetadata(To, pSource, surfaces, C4Rect(0, 0, iWidth, iHeight));
#endif
}

bool C4LandscapeRenderGL::UpdateMetadata(C4Rect To, C4Landscape *pSource,
                                       const MetadataSurfaces &target, const C4Rect &textureRect)
{
	C4Rect local(To.x - textureRect.x, To.y - textureRect.y, To.Wdt, To.Hgt);
	C4TexRef *texture[C4LR_SurfaceCount];
	for (int i = 0; i < C4LR_SurfaceCount; ++i)
	{
		texture[i] = target[i]->texture.get();
		if (!texture[i] || !texture[i]->LockForUpdate(local))
		{
			for (int j = 0; j < i; ++j) texture[j]->Unlock();
			return false;
		}
	}

	const bool wrapX = pSource->XAxis.period != 0, wrapY = pSource->YAxis.period != 0;
	auto sample = [pSource](int x, int y)
	{
		pSource->Normalize(x, y);
		return pSource->_GetPlacement(x, y);
	};
	const int placementSumsWidth = C4LR_BiasDistanceX * 2 + To.Wdt;
	C4MapParallelForRows(0, To.Hgt, To.Wdt, [&](int32_t y_start, int32_t y_end) {
		// Initialize up & down placement arrays for this stripe's starting row y_start.
		std::unique_ptr<int[]> placementSumsUpBuf(new int [placementSumsWidth * 2]);
		int *placementSumsUp = placementSumsUpBuf.get();
		int *placementSumsDown = placementSumsUp + placementSumsWidth;
		const int baseY = To.y + y_start;
		for (int x = 0; x < placementSumsWidth; x++)
		{
			placementSumsUp[x] = 0;
			placementSumsDown[x] = 0;
			const int sx = To.x + x - C4LR_BiasDistanceX;
			if (!wrapX && (sx < 0 || sx >= iWidth)) continue;
			for (int dy = 1; dy <= (wrapY ? C4LR_BiasDistanceY : std::min(C4LR_BiasDistanceY, baseY)); dy++)
				placementSumsUp[x] += sample(sx, baseY - dy);
			for (int dy = 1; dy <= (wrapY ? C4LR_BiasDistanceY : std::min(C4LR_BiasDistanceY, iHeight - 1 - baseY)); dy++)
				placementSumsDown[x] += sample(sx, baseY + dy);
		}

		for (int y = y_start; y < y_end; y++)
		{
			int sumLeft = 0, sumRight = 0;
			for (int x = 1; x <= (wrapX ? C4LR_BiasDistanceX : std::min(C4LR_BiasDistanceX, To.x)); x++)
				sumLeft += sample(To.x - x, To.y + y);
			for (int x = 1; x <= (wrapX ? C4LR_BiasDistanceX : std::min(C4LR_BiasDistanceX, iWidth - 1 - To.x)); x++)
				sumRight += sample(To.x + x, To.y + y);
			for (int i = 1; i <= C4LR_BiasDistanceX; i++)
			{
				sumLeft += placementSumsUp[C4LR_BiasDistanceX - i];
				sumLeft += placementSumsDown[C4LR_BiasDistanceX - i];
				sumRight += placementSumsUp[C4LR_BiasDistanceX + i];
				sumRight += placementSumsDown[C4LR_BiasDistanceX + i];
			}

			int sumUp = 0, sumDown = 0;
			for (int i = -C4LR_BiasDistanceX; i <= C4LR_BiasDistanceX; i++)
			{
				sumUp += placementSumsUp[C4LR_BiasDistanceX + i];
				sumDown += placementSumsDown[C4LR_BiasDistanceX + i];
			}

			int x = 0;
			for (; x < To.Wdt; x++)
			{
				int cx = To.x + x, cy = To.y + y;
				pSource->Normalize(cx, cy);
				int pixel = pSource->_GetPix(cx, cy);
				int placement = pSource->_GetPlacement(cx, cy);

				const int horizontalFactor = C4LR_BiasDistanceX * (2 * C4LR_BiasDistanceY + 1);
				int horizontalBias = std::max(0, placement * horizontalFactor - sumRight) -
				                     std::max(0, placement * horizontalFactor - sumLeft);
				const int verticalFactor = C4LR_BiasDistanceY * (2 * C4LR_BiasDistanceX + 1);
				int verticalBias = std::max(0, placement * verticalFactor - sumDown) -
				                   std::max(0, placement * verticalFactor - sumUp);

				const int maximumPlacementDifference = 40;
				int horizontalBiasScaled = Clamp(horizontalBias * 127 / maximumPlacementDifference / horizontalFactor + 128, 0, 255);
				int verticalBiasScaled = Clamp(verticalBias * 127 / maximumPlacementDifference / verticalFactor + 128, 0, 255);

				unsigned char data[C4LR_SurfaceCount * 4] = {};
				data[C4LR_Material] = pixel;
				data[C4LR_BiasX] = horizontalBiasScaled;
				data[C4LR_BiasY] = verticalBiasScaled;
				data[C4LR_Scaler] = CalculateScalerBitmask(cx, cy, pSource);
				data[C4LR_Place] = placement;

				for (int i = 0; i < C4LR_SurfaceCount; i++)
					texture[i]->SetPix(local.x + x, local.y + y,
						RGBA(data[i * 4 + 0], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]));

				if (x < To.Wdt - 1)
				{
					sumLeft -= placementSumsUp[x] + placementSumsDown[x];
					sumLeft += placementSumsUp[x + C4LR_BiasDistanceX] + placementSumsDown[x + C4LR_BiasDistanceX];
					sumRight -= placementSumsUp[x + C4LR_BiasDistanceX + 1] + placementSumsDown[x + C4LR_BiasDistanceX + 1];
					sumUp -= placementSumsUp[x];
					sumDown -= placementSumsDown[x];
					sumRight += placementSumsUp[x + 2 * C4LR_BiasDistanceX + 1] + placementSumsDown[x + 2 * C4LR_BiasDistanceX + 1];
					sumUp += placementSumsUp[x + 2 * C4LR_BiasDistanceX + 1];
					sumDown += placementSumsDown[x + 2 * C4LR_BiasDistanceX + 1];
				}

				if (wrapX || x + To.x + 1 < iWidth)
					sumRight -= sample(To.x + x + 1, To.y + y);
				if (wrapX || To.x + x + C4LR_BiasDistanceX + 1 < iWidth)
					sumRight += sample(To.x + x + C4LR_BiasDistanceX + 1, To.y + y);
				sumLeft += placement;
				if (wrapX || To.x + x - C4LR_BiasDistanceX >= 0)
					sumLeft -= sample(To.x + x - C4LR_BiasDistanceX, To.y + y);

				if (wrapX || To.x + x >= C4LR_BiasDistanceX)
				{
					if (wrapY || To.y + y + 1 < iHeight)
						placementSumsDown[x] -= sample(To.x + x - C4LR_BiasDistanceX, To.y + y + 1);
					if (wrapY || To.y + y + C4LR_BiasDistanceY + 1 < iHeight)
						placementSumsDown[x] += sample(To.x + x - C4LR_BiasDistanceX, To.y + y + C4LR_BiasDistanceY + 1);
					if (wrapY || To.y + y - C4LR_BiasDistanceY >= 0)
						placementSumsUp[x] -= sample(To.x + x - C4LR_BiasDistanceX, To.y + y - C4LR_BiasDistanceY);
					placementSumsUp[x] += sample(To.x + x - C4LR_BiasDistanceX, To.y + y);
				}
			}

			if (wrapX || To.x + x >= C4LR_BiasDistanceX)
			{
				for (; x < (wrapX ? placementSumsWidth : std::min(placementSumsWidth, iWidth - To.x + C4LR_BiasDistanceX)); x++)
				{
					if (wrapY || To.y + y + 1 < iHeight)
						placementSumsDown[x] -= sample(To.x + x - C4LR_BiasDistanceX, To.y + y + 1);
					if (wrapY || To.y + y + C4LR_BiasDistanceY + 1 < iHeight)
						placementSumsDown[x] += sample(To.x + x - C4LR_BiasDistanceX, To.y + y + C4LR_BiasDistanceY + 1);
					if (wrapY || To.y + y - C4LR_BiasDistanceY >= 0)
						placementSumsUp[x] -= sample(To.x + x - C4LR_BiasDistanceX, To.y + y - C4LR_BiasDistanceY);
					placementSumsUp[x] += sample(To.x + x - C4LR_BiasDistanceX, To.y + y);
				}
			}
		}
	});

	for (auto *surface : texture)
		surface->Unlock();
	return true;
}

/** Returns the data used for the scaler shader for the given pixel. It is a 8-bit bitmask. The bits stand for the 8
    neighbouring pixels in this order:
	  1 2 3
	  4 . 5
	  6 7 8
	... and denote whether the pixels belongs to the same group as this pixel.
	*/
int C4LandscapeRenderGL::CalculateScalerBitmask(int cx, int cy, C4Landscape *pSource)
{
	const int pixel = pSource->_GetPix(cx, cy);
	const int placement = pSource->_GetPlacement(cx, cy);
	// Only the immediate neighbours can be outside the landscape.
	const int left = cx ? cx - 1 : pSource->XAxis.period - 1;
	const int right = cx + 1 == iWidth && pSource->XAxis.period ? 0 : cx + 1;
	const int up = cy ? cy - 1 : pSource->YAxis.period - 1;
	const int down = cy + 1 == iHeight && pSource->YAxis.period ? 0 : cy + 1;

	int neighbours[8] = {};
	if (up >= 0)
	{
		if (left >= 0) neighbours[0] = pSource->_GetPix(left, up);
		neighbours[1] = pSource->_GetPix(cx, up);
		if (right < iWidth) neighbours[2] = pSource->_GetPix(right, up);
	}
	if (left >= 0) neighbours[3] = pSource->_GetPix(left, cy);
	if (right < iWidth) neighbours[4] = pSource->_GetPix(right, cy);
	if (down < iHeight)
	{
		if (left >= 0) neighbours[5] = pSource->_GetPix(left, down);
		neighbours[6] = pSource->_GetPix(cx, down);
		if (right < iWidth) neighbours[7] = pSource->_GetPix(right, down);
	}

	// Look for highest-placement material in our surroundings
	int maxPixel = pixel, maxPlacement = placement;
	for(int neighbour : neighbours)
	{
		int tempPlacement = MatPlacement(PixCol2Mat(neighbour));
		if(tempPlacement > maxPlacement || (tempPlacement == maxPlacement && neighbour > maxPixel) )
		{
			maxPixel = neighbour;
			maxPlacement = tempPlacement;
		}
	}

	// Scaler calculation depends on whether this is the highest-placement material around
	int scaler = 0;
	if(maxPixel == pixel)
	{
		// If yes, we consider all other materials as "other"
		for(int i = 0; i < 8; i++)
			if(neighbours[i] == pixel)
				scaler += (1<<i);

	} else {

		// Otherwise, we *only* consider the highest-placement material as "other"
		for(int i = 0; i < 8; i++)
			if(neighbours[i] != maxPixel)
				scaler += (1<<i);
	}
	return scaler;
}

const char *C4LandscapeRenderGL::UniformNames[C4LRU_Count+1];

bool C4LandscapeRenderGL::LoadShader(C4GroupSet *pGroups, C4Shader& shader, const char* name, int ssc)
{
	// Setup #defines
	shader.AddDefine("OPENCLONK");
	shader.AddDefine("OC_LANDSCAPE");
	if(ssc & C4SSC_LIGHT) shader.AddDefine("OC_DYNAMIC_LIGHT"); // sample light from light texture

	// Create vertex shader
	shader.LoadVertexSlices(pGroups, "LandscapeVertexShader.glsl");

	// Then load slices for fragment shader
	shader.LoadFragmentSlices(pGroups, "CommonShader.glsl");
	shader.LoadFragmentSlices(pGroups, "LandscapeShader.glsl");

	// Categories for script shaders.
	shader.SetScriptCategories({"Common", "Landscape"});

	// Make attribute name map
	const char* AttributeNames[C4LRA_Count + 1];
	AttributeNames[C4LRA_Position] = "oc_Position";
	AttributeNames[C4LRA_LandscapeTexCoord] = "oc_LandscapeTexCoord";
	AttributeNames[C4LRA_LightTexCoord] = "oc_LightTexCoord"; // unused if no dynamic light
	AttributeNames[C4LRA_Count] = nullptr;

	// Initialise!
	if (!shader.Init(name, UniformNames, AttributeNames)) {
		shader.ClearSlices();
		return false;
	}

	return true;
}

bool C4LandscapeRenderGL::LoadShaders(C4GroupSet *pGroups)
{
	// First, clear out all existing shaders
	ClearShaders();

	// Make uniform name map
	ZeroMem(UniformNames, sizeof(UniformNames));
	UniformNames[C4LRU_ProjectionMatrix]  = "projectionMatrix";
	UniformNames[C4LRU_LandscapeTex]      = "landscapeTex";
	UniformNames[C4LRU_ScalerTex]         = "scalerTex";
	UniformNames[C4LRU_MaterialTex]       = "materialTex";
	UniformNames[C4LRU_LightTex]          = "lightTex";
	UniformNames[C4LRU_AmbientTex]        = "ambientTex";
	UniformNames[C4LRU_Gamma]             = "gamma";
	UniformNames[C4LRU_Resolution]        = "resolution";
#ifdef OC_PLATFORM_WEB
	UniformNames[C4LRU_MetadataTile]      = "metadataTile";
#endif
	UniformNames[C4LRU_Center]            = "center";
	UniformNames[C4LRU_MatMapTex]         = "matMapTex";
	UniformNames[C4LRU_MaterialDepth]     = "materialDepth";
	UniformNames[C4LRU_MaterialSize]      = "materialSize";
	UniformNames[C4LRU_AmbientBrightness] = "ambientBrightness";
	UniformNames[C4LRU_AmbientColor]      = "ambientColor";
	UniformNames[C4LRU_AmbientTransform]  = "ambientTransform";
	UniformNames[C4LRU_Modulation]        = "clrMod";
	UniformNames[C4LRU_FrameCounter]      = "frameCounter";
	UniformNames[C4LRU_Time]              = "time";

	if(!LoadShader(pGroups, Shader, "landscape", 0))
		return false;
	if(!LoadShader(pGroups, ShaderLight, "landscapeLight", C4SSC_LIGHT))
		return false;

	return true;
}

bool C4LandscapeRenderGL::InitVBO()
{
	// Our VBO needs to hold 4 vertices with 6 floats each.
	assert(hVBO == 0);
	glGenBuffers(1, &hVBO);
	glBindBuffer(GL_ARRAY_BUFFER, hVBO);
	glBufferData(GL_ARRAY_BUFFER, 24 * sizeof(float), nullptr, GL_STREAM_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	// Also allocate the VAO IDs
	assert(hVAOIDLight == 0);
	assert(hVAOIDNoLight == 0);
	hVAOIDLight = C4Application::Instance().pGL->GenVAOID();
	hVAOIDNoLight = C4Application::Instance().pGL->GenVAOID();
	return true;
}

void C4LandscapeRenderGL::ClearShaders()
{
	if (Shader.Initialised())
	{
		Shader.Clear();
		Shader.ClearSlices();
	}

	if (ShaderLight.Initialised())
	{
		ShaderLight.Clear();
		ShaderLight.ClearSlices();
	}
}

bool C4LandscapeRenderGL::LoadScaler(C4GroupSet *pGroups)
{
	// Search for scaler
	C4Group *pGroup = pGroups->FindEntry(C4CFN_LandscapeScaler);
	if(!pGroup) return false;
	// Load scaler from group
	if(!fctScaler.Load(*pGroup, C4CFN_LandscapeScaler, C4FCT_Full, C4FCT_Full, false, 0))
		return false;
	// Check size
	const int iOrigWdt = 8 * 3, iOrigHgt = 4 * 8 * 3;
	const int iFactor = fctScaler.Wdt / iOrigWdt;
	if(fctScaler.Wdt != iFactor * iOrigWdt || fctScaler.Hgt != iFactor * iOrigHgt)
	{
		LogF("  gl: Unexpected scaler size - should be multiple of %dx%d!", iOrigWdt, iOrigHgt);
		return false;
	}
	// Walk through all lookups we have in the texture and decide where
	// to look for the "other" pixel. This might not be unique later on,
	// so it is a good idea to have a proper priority order here.
	fctScaler.Surface->Lock();
	int i;
	for (i = 0; i < 8 * 4 * 8; i++) {
		// Decode from ID what pixels are expected to be set in this case
		enum Px      { NW,  N, NE,  W,  E, SW, S, SE, X };
		int p_x[9] = { -1,  0,  1, -1,  1, -1, 0, 1,  0 };
		int p_y[9] = { -1, -1, -1,  0,  0,  1, 1, 1,  0 };
		bool pxAt[X];
		for(int j = 0; j < X; j++)
			pxAt[j] = !!(i & (1 << j));
		// Oc = octant borders. Set up arrays to get righthand border
		// of an octant, in a way that we can easily rotate further.
		enum Oc { NWW, NEE, SWW, SEE, NNW, NNE, SSW, SSE };
		int p2a[8] = { 5, 6, 7, 4, 0, 3, 2, 1 };
		Oc a2o[8] = { SEE, SSE, SSW, SWW, NWW, NNW, NNE, NEE };
		// Decide in which octant we want to interpolate towards
		// which pixel. Pick the nearest unset pixel using a special
		// priority order.
		Px opx[8] = { X,X,X,X,X,X,X,X };
		#define INTERPOLATE(x,da) do { \
			int y = a2o[(8+p2a[x]+(da)) % 8];\
			if (!pxAt[x] && opx[y] == X) opx[y] = x; \
		} while(false)
		for(int j = 0; j < 4; j++) {
			// vertical
			INTERPOLATE(N, j); INTERPOLATE(N, -j-1);
			INTERPOLATE(S, j); INTERPOLATE(S, -j-1);
			// horizontal
			INTERPOLATE(W, j); INTERPOLATE(W, -j-1);
			INTERPOLATE(E, j); INTERPOLATE(E, -j-1);
			// diagonals
			INTERPOLATE(NW, j); INTERPOLATE(NW, -j-1);
			INTERPOLATE(SW, j); INTERPOLATE(SW, -j-1);
			INTERPOLATE(NE, j); INTERPOLATE(NE, -j-1);
			INTERPOLATE(SE, j); INTERPOLATE(SE, -j-1);			
		}
		// Decide in which octants we will not interpolate normals.
		// It doesn't make sense when there's another material in that
		// general direction, as then the bias of that will factor into
		// the interpolation, giving bright borders on dark shading,
		// and vice-versa.
		bool noNormals[8];
		noNormals[NNW] = noNormals[NWW] = !pxAt[W] || !pxAt[NW] || !pxAt[N];
		noNormals[NNE] = noNormals[NEE] = !pxAt[E] || !pxAt[NE] || !pxAt[N];
		noNormals[SSW] = noNormals[SWW] = !pxAt[W] || !pxAt[SW] || !pxAt[S];
		noNormals[SSE] = noNormals[SEE] = !pxAt[E] || !pxAt[SE] || !pxAt[S];
		// Set blue and green components to relative coordinates of
		// "other" pixel, and alpha to mix param for normals
		const int x0 = (i % 8) * 3 * iFactor;
		const int y0 = (i / 8) * 3 * iFactor;
		const int iPxs = 3 * iFactor;
		int y, x;

		for(y = 0; y < iPxs; y++)
		{
			for(x = 0; x < iPxs; x++)
			{
				// Find out in which octagon we are
				int oct = 0;
				if(2 * x >= iPxs) oct+=1;
				if(2 * y >= iPxs) oct+=2;
				if((x >= y) != (x >= iPxs - y)) oct+=4;
				// Get pixel, do processing
				uint32_t pix = fctScaler.Surface->GetPixDw(x0+x, y0+y, false);
				uint8_t val = GetGreenValue(pix);
				if(val >= 250) val = 255;
				uint8_t bx = 64 * (p_x[opx[oct]] + 1);
				uint8_t by = 64 * (p_y[opx[oct]] + 1);
				uint8_t bn = (noNormals[oct] ? 255 : 1);
				fctScaler.Surface->SetPixDw(x0+x, y0+y, RGBA(val, bx, by, bn));
			}
		}
	}
	return fctScaler.Surface->Unlock();
}

int32_t C4LandscapeRenderGL::LookupTextureTransition(const char *szFrom, const char *szTo)
{
	// Is this actually a transition? Otherwise we're looking for a single texture
	bool fTransit = !SEqual(szFrom, szTo);
	// Look for a position in the map where the textures appear in sequence
	uint32_t i;
	for(i = 1; i < MaterialTextureMap.size(); i++)
	{
		if(MaterialTextureMap[i] == szFrom)
		{
			// Single texture: We're done
			if(!fTransit) return i;
			// Check next texture as well
			if(i + 1 >= MaterialTextureMap.size())
				return -1;
			if(MaterialTextureMap[i+1] == szTo)
				return i;
		}
	}
	return -1;
}

void C4LandscapeRenderGL::AddTextureTransition(const char *szFrom, const char *szTo)
{
	// Empty?
	if (!szFrom || !szTo) return;
	// First try the lookup (both directions)
	if (LookupTextureTransition(szFrom, szTo) >= 0) return;
	if (LookupTextureTransition(szTo, szFrom) >= 0) return;
	// Single texture? Add it as single
	if (SEqual(szTo, szFrom))
		MaterialTextureMap.emplace_back(szFrom);
	// Have one of the textures at the end of the list?
	else if(MaterialTextureMap.back() == szFrom)
		MaterialTextureMap.emplace_back(szTo);
	else if(MaterialTextureMap.back() == szTo)
		MaterialTextureMap.emplace_back(szFrom);
	else
	{
		// Otherwise add both
		MaterialTextureMap.emplace_back(szFrom);
		MaterialTextureMap.emplace_back(szTo);
	}
}

void C4LandscapeRenderGL::AddTextureAnim(const char *szTextureAnim)
{
	if(!szTextureAnim) return;
#ifdef DEBUG_SEPERATOR_TEXTURES
	// Save back count of textures at start
	uint32_t iStartTexCount = MaterialTextureMap.size();
#endif
	// Add all individual transitions
	const char *pFrom = szTextureAnim;
	for(;;)
	{
		// Get next phase
		const char *pTo = strchr(pFrom, '-');
		if(!pTo) pTo = szTextureAnim; else pTo++;
		// Add transition
		std::string From(TextUntil(pFrom, '-'));
		std::string To(TextUntil(pTo, '-'));
		AddTextureTransition(From.c_str(), To.c_str());
		// Advance
		if(pTo == szTextureAnim) break;
		pFrom = pTo;
	}
#ifdef DEBUG_SEPERATOR_TEXTURES
	// Add a seperator texture, if we added any new ones
	if(MaterialTextureMap.size() > iStartTexCount)
		MaterialTextureMap.emplace_back(SEPERATOR_TEXTURE);
#endif
}

void C4LandscapeRenderGL::AddTexturesFromMap(C4TextureMap *pMap)
{
	// Go through used texture (animations) and add all phases to our map

	// Note: We can be smarter here, for example add longer animations
	//       first in order to make better reuse of 3D texture slots.
	//       We could even make a full-blown optimization problem out of it.
	//       Future work...

	const C4TexMapEntry *pEntry;
	for(int32_t i = 0; (pEntry = pMap->GetEntry(i)); i++)
		// ToDo: Properly handle jumping back
		AddTextureAnim(pEntry->GetTextureName());

}

void C4LandscapeRenderGL::BuildMatMap(uint32_t *pTex)
{
	// TODO: Still merely an inefficient placeholder for things to come...

	// Build material-texture map (depth parameter where to find appropriate texture)
	for(int pix = 0; pix < 256; pix++)
	{
		// Look up indexed entry
		const C4TexMapEntry *pEntry = pTexs->GetEntry(PixCol2Tex(uint8_t(pix)));
		if(!pEntry->GetTextureName())
		{
			// Undefined textures transparent
			pTex[2*pix] = 0;
			pTex[2*pix+1] = RGBA(0,0,0,255);
			continue;
		}

		// Got animation?
		int iPhases = 1; const char *p = pEntry->GetTextureName();
		while((p = strchr(p, '-'))) { p++; iPhases++; }
		// Hard-coded hack. Fix me!
		C4Material *pMaterial = pEntry->GetMaterial();
		const int iPhaseLength = pMaterial->AnimationSpeed;
		float phase = 0;
		if (iPhases > 1) {
			phase = C4TimeMilliseconds::Now().AsInt() % (iPhases * iPhaseLength);
			phase /= iPhaseLength;
		}

		// Find our transition
		const char *pFrom = pEntry->GetTextureName();
		float gTexCoo = 0;
		for(int iP = 0;; iP++)
		{
			// Get next phase
			const char *pTo = strchr(pFrom, '-');
			if(!pTo) pTo = pEntry->GetTextureName(); else pTo++;
			// Add transition
			if(iP == int(phase))
			{
				std::string From(TextUntil(pFrom, '-'));
				std::string To(TextUntil(pTo, '-'));
				// Find transition
				int iTrans;
				if ((iTrans = LookupTextureTransition(From.c_str(), To.c_str())) >= 0)
					gTexCoo = float(iTrans) + fmod(phase, 1.0f);
				else if ((iTrans = LookupTextureTransition(To.c_str(), From.c_str())) >= 0)
					gTexCoo = float(iTrans) + 1.0 - fmod(phase, 1.0f);
				break;
			}
			// Advance
			pFrom = pTo;
		}

		// Assign texture
		int iTexCoo = int((gTexCoo * 256.0 / iMaterialTextureDepth) + 0.5);
		pTex[2*pix] = RGBA(
			Clamp(pMaterial->LightEmit[0], 0, 255),
			Clamp(pMaterial->LightEmit[1], 0, 255),
			Clamp(pMaterial->LightEmit[2], 0, 255),
			iTexCoo);
		pTex[2*pix+1] = RGBA(
			Clamp(pMaterial->LightSpot[0], 0, 255),
			Clamp(pMaterial->LightSpot[1], 0, 255),
			Clamp(pMaterial->LightSpot[2], 0, 255),
			Clamp(pMaterial->LightAngle, 0, 255));
	}
}

void C4LandscapeRenderGL::Draw(const C4TargetFacet &cgo, const C4FoWRegion *Light, uint32_t clrMod)
{
	// Must have GL and be initialized
	if(!C4Application::Instance().pGL && !Shader.Initialised() && !ShaderLight.Initialised()) return;
	
	// prepare rendering to surface
	C4Surface *sfcTarget = cgo.Surface;
	if (!C4Application::Instance().pGL->PrepareRendering(sfcTarget)) return;

	// Choose the right shader depending on whether we have dynamic lighting or not
	const C4Shader* shader = &Shader;
	if (Light) shader = &ShaderLight;
	if (!shader->Initialised()) return;

	// Activate shader
	C4ShaderCall ShaderCall(shader);
	ShaderCall.Start();

	// Bind data
	ShaderCall.SetUniformMatrix4x4(C4LRU_ProjectionMatrix, C4Application::Instance().pGL->GetProjectionMatrix());
	ShaderCall.SetUniform3fv(C4LRU_Gamma, 1, C4Application::Instance().pGL->gammaOut);
	ShaderCall.SetUniform2f(C4LRU_Resolution, iWidth, iHeight);
	float centerX = float(cgo.TargetX)+float(cgo.Wdt)/2,
		  centerY = float(cgo.TargetY)+float(cgo.Hgt)/2;
	ShaderCall.SetUniform2f(C4LRU_Center,
	                        centerX / float(iWidth),
	                        centerY / float(iHeight));
	ShaderCall.SetUniform1f(C4LRU_MaterialDepth, float(iMaterialTextureDepth));
	ShaderCall.SetUniform2f(C4LRU_MaterialSize,
	                        float(iMaterialWidth) / C4Game::Active().C4S.Landscape.MaterialZoom,
	                        float(iMaterialHeight) / C4Game::Active().C4S.Landscape.MaterialZoom);
	const float fMod[4] = {
		((clrMod >> 16) & 0xff) / 255.0f,
		((clrMod >>  8) & 0xff) / 255.0f,
		((clrMod      ) & 0xff) / 255.0f,
		((clrMod >> 24) & 0xff) / 255.0f
	};
	ShaderCall.SetUniform4fv(C4LRU_Modulation, 1, fMod);

	if (Light)
	{
		const FLOAT_RECT ViewportRect = Light->getViewportRegion();
		const C4Rect ClipRect = C4Application::Instance().pDraw->GetClipRect();
		const C4Rect OutRect = C4Application::Instance().pDraw->GetOutRect();
		float ambientTransform[6];
		Light->getFoW()->Ambient.GetFragTransform(ViewportRect, ClipRect, OutRect, ambientTransform);
		ShaderCall.SetUniformMatrix2x3fv(C4LRU_AmbientTransform, 1, ambientTransform);
		ShaderCall.SetUniform1f(C4LRU_AmbientBrightness, Light->getFoW()->Ambient.GetBrightness());
		ShaderCall.SetUniform3fv(C4LRU_AmbientColor, 1, Light->getFoW()->Ambient.GetColorRGB());
	}

	// time information
	ShaderCall.SetUniform1i(C4LRU_FrameCounter, C4Game::Active().FrameCounter);
	const auto now = std::chrono::steady_clock::now();
	const int epoch = std::chrono::duration_cast<std::chrono::milliseconds>(now - TimerStart).count();
	ShaderCall.SetUniform1i(C4LRU_Time, epoch);

	C4Application::Instance().pDraw->scriptUniform.Apply(ShaderCall);

	// Reserve units before binding the viewport and material textures.
	GLint metadataUnits[C4LR_SurfaceCount];
	for (int i = 0; i < C4LR_SurfaceCount; ++i)
		metadataUnits[i] = ShaderCall.AllocTexUnit(-1) - GL_TEXTURE0;
	ShaderCall.SetUniform1iv(C4LRU_LandscapeTex, C4LR_SurfaceCount, metadataUnits);
	if(Light && ShaderCall.AllocTexUnit(C4LRU_LightTex))
	{
		glBindTexture(GL_TEXTURE_2D, Light->getSurfaceName());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	}
	if(Light && ShaderCall.AllocTexUnit(C4LRU_AmbientTex))
	{
		glBindTexture(GL_TEXTURE_2D, Light->getFoW()->Ambient.Tex);
	}
	if(ShaderCall.AllocTexUnit(C4LRU_ScalerTex))
	{
		glBindTexture(GL_TEXTURE_2D, fctScaler.Surface->texture->texName);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	}
	if(ShaderCall.AllocTexUnit(C4LRU_MaterialTex))
	{
		glBindTexture(GL_TEXTURE_2D_ARRAY, hMaterialTexture);
	}
	if(ShaderCall.AllocTexUnit(C4LRU_MatMapTex))
	{
		uint32_t MatMap[2*256];
		BuildMatMap(MatMap);
		// Upload as 512x1 RGBA8 2D texture (works in both Desktop GL 3.2 and GLES 3.0),
		// preserving the original little-endian byte order expected by LandscapeShader.glsl.
		uint8_t lookup[sizeof(MatMap)];
		for (size_t i = 0; i < 2 * 256; ++i)
		{
			lookup[4 * i] = static_cast<uint8_t>(MatMap[i]);
			lookup[4 * i + 1] = static_cast<uint8_t>(MatMap[i] >> 8);
			lookup[4 * i + 2] = static_cast<uint8_t>(MatMap[i] >> 16);
			lookup[4 * i + 3] = static_cast<uint8_t>(MatMap[i] >> 24);
		}
		glBindTexture(GL_TEXTURE_2D, matMapTexture);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2 * 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, lookup);
	}

	C4GLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
#ifdef OC_PLATFORM_WEB
	const auto &land = C4Landscape::Active();
	land.ForEachImage(cgo.TargetX, cgo.TargetY, cgo.Wdt, cgo.Hgt, 0, 0, iWidth, iHeight, [&](int dx, int dy)
	{
		DrawMetadataTiles(cgo, dx, dy, Light, metadataUnits, ShaderCall);
	});
#else
	const FLOAT_RECT worldRect{cgo.TargetX, cgo.TargetX + cgo.Wdt, cgo.TargetY, cgo.TargetY + cgo.Hgt};
	DrawMetadata(cgo, Light, worldRect, surfaces, metadataUnits, ShaderCall);
#endif
	ShaderCall.Finish();
}

#ifdef OC_PLATFORM_WEB
void C4LandscapeRenderGL::DrawMetadataTiles(const C4TargetFacet &cgo, int dx, int dy, const C4FoWRegion *Light,
                                           const GLint *units, C4ShaderCall &call)
{
	if (!metadataSource || cgo.Wdt <= 0 || cgo.Hgt <= 0) return;

	const auto &land = C4Landscape::Active();
	// Select tiles in the base landscape, but draw in the continuous viewport
	// coordinates used by the light framebuffer, including after multiple laps.
	const float left = cgo.TargetX - dx, top = cgo.TargetY - dy;
	const FLOAT_RECT view{
		land.XAxis.period ? std::max(0.f, left) : left,
		land.XAxis.period ? std::min(float(iWidth), left + cgo.Wdt) : left + cgo.Wdt,
		land.YAxis.period ? std::max(0.f, top) : top,
		land.YAxis.period ? std::min(float(iHeight), top + cgo.Hgt) : top + cgo.Hgt};
	if (view.right <= view.left || view.bottom <= view.top) return;
	const auto tileOrigin = [&](float position, int worldSize)
	{
		return Clamp(static_cast<int>(position), 0, worldSize - 1) / metadataTileSize * metadataTileSize;
	};
	const int firstX = tileOrigin(std::floor(view.left), iWidth);
	const int lastX = tileOrigin(std::ceil(view.right) - 1, iWidth);
	const int firstY = tileOrigin(std::floor(view.top), iHeight);
	const int lastY = tileOrigin(std::ceil(view.bottom) - 1, iHeight);
	for (int y = firstY; y <= lastY; y += metadataTileSize)
		for (int x = firstX; x <= lastX; x += metadataTileSize)
		{
			// Units for light, ambient and lookup must survive uploads on cache misses.
			glActiveTexture(GL_TEXTURE0 + units[0]);
			const MetadataTile *tile = GetMetadataTile(x, y);
			if (!tile) continue;
			const C4Rect &textureRect = tile->textureRect;
			call.SetUniform4f(C4LRU_MetadataTile, textureRect.x + dx, textureRect.y + dy, textureRect.Wdt, textureRect.Hgt);
			// The edge tiles keep world-edge clamping for views extending outside the map.
			const FLOAT_RECT worldRect{
				dx + (x == 0 ? view.left : std::max(view.left, float(x))),
				dx + (x + metadataTileSize >= iWidth ? view.right : std::min(view.right, float(x + metadataTileSize))),
				dy + (y == 0 ? view.top : std::max(view.top, float(y))),
				dy + (y + metadataTileSize >= iHeight ? view.bottom : std::min(view.bottom, float(y + metadataTileSize))),
			};
			DrawMetadata(cgo, Light, worldRect, tile->surfaces, units, call);
		}
}
#endif

void C4LandscapeRenderGL::DrawMetadata(const C4TargetFacet &cgo, const C4FoWRegion *Light,
                                      const FLOAT_RECT &worldRect, const MetadataSurfaces &target,
                                      const GLint *units, C4ShaderCall &call)
{
	const GLenum filter = C4Application::Instance().pGL->Zoom == 1.0 ? GL_NEAREST : GL_LINEAR;
	for (int i = 0; i < C4LR_SurfaceCount; ++i)
	{
		glActiveTexture(GL_TEXTURE0 + units[i]);
		glBindTexture(GL_TEXTURE_2D, target[i]->texture->texName);
#ifndef OC_PLATFORM_WEB
		// The native metadata texture covers exactly one landscape.
		const auto &land = C4Landscape::Active();
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, land.XAxis.period ? GL_REPEAT : GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, land.YAxis.period ? GL_REPEAT : GL_CLAMP_TO_EDGE);
#endif
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	}

	// Both adjacent tiles transform their common edge from the same world coordinate.
	float tx = cgo.X, ty = cgo.Y;
	C4Application::Instance().pGL->ApplyZoom(tx, ty);
	const FLOAT_RECT tTexBlt{
		tx + (worldRect.left - cgo.TargetX) * C4Application::Instance().pGL->Zoom,
		tx + (worldRect.right - cgo.TargetX) * C4Application::Instance().pGL->Zoom,
		ty + (worldRect.top - cgo.TargetY) * C4Application::Instance().pGL->Zoom,
		ty + (worldRect.bottom - cgo.TargetY) * C4Application::Instance().pGL->Zoom
	};
	const FLOAT_RECT fTexBlt{
		worldRect.left / iWidth, worldRect.right / iWidth,
		worldRect.top / iHeight, worldRect.bottom / iHeight
	};

	// Prepare vertex data
	float vtxData[24];
	float* pos = &vtxData[0];
	float* tex = &vtxData[8];
	float* lightTex = &vtxData[16];

	pos[0] = tTexBlt.left;
	pos[1] = tTexBlt.top;
	pos[2] = tTexBlt.right;
	pos[3] = tTexBlt.top;
	pos[4] = tTexBlt.left;
	pos[5] = tTexBlt.bottom;
	pos[6] = tTexBlt.right;
	pos[7] = tTexBlt.bottom;

	tex[0] = fTexBlt.left;
	tex[1] = fTexBlt.top;
	tex[2] = fTexBlt.right;
	tex[3] = fTexBlt.top;
	tex[4] = fTexBlt.left;
	tex[5] = fTexBlt.bottom;
	tex[6] = fTexBlt.right;
	tex[7] = fTexBlt.bottom;

	unsigned int nFloats = 16;
	if (Light)
	{
		FLOAT_RECT lTexBlt;
		const C4Rect LightRect = Light->getRegion();
		int32_t iLightWdt = Light->getSurfaceWidth(),
			iLightHgt = Light->getSurfaceHeight();
		lTexBlt.left = (worldRect.left - LightRect.x) / iLightWdt;
		lTexBlt.top = 1.0f - (worldRect.top - LightRect.y) / iLightHgt;
		lTexBlt.right = (worldRect.right - LightRect.x) / iLightWdt;
		lTexBlt.bottom = 1.0f - (worldRect.bottom - LightRect.y) / iLightHgt;

		lightTex[0] = lTexBlt.left;
		lightTex[1] = lTexBlt.top;
		lightTex[2] = lTexBlt.right;
		lightTex[3] = lTexBlt.top;
		lightTex[4] = lTexBlt.left;
		lightTex[5] = lTexBlt.bottom;
		lightTex[6] = lTexBlt.right;
		lightTex[7] = lTexBlt.bottom;
		nFloats = 24;
	}

	// Upload vertex data
	glBindBuffer(GL_ARRAY_BUFFER, hVBO);
	glBufferSubData(GL_ARRAY_BUFFER, 0, nFloats * sizeof(float), vtxData);

	// Bind VAO
	unsigned int vaoid = Light ? hVAOIDLight : hVAOIDNoLight;
	GLuint vao;
	const bool has_vao = C4Application::Instance().pGL->GetVAO(vaoid, vao);
	glBindVertexArray(vao);
	if (!has_vao)
	{
		// Setup state
		glEnableVertexAttribArray(call.GetAttribute(C4LRA_Position));
		glEnableVertexAttribArray(call.GetAttribute(C4LRA_LandscapeTexCoord));
		if (Light)
			glEnableVertexAttribArray(call.GetAttribute(C4LRA_LightTexCoord));

		glVertexAttribPointer(call.GetAttribute(C4LRA_Position), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
		glVertexAttribPointer(call.GetAttribute(C4LRA_LandscapeTexCoord), 2, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<const uint8_t*>(8 * sizeof(float)));
		if (Light)
			glVertexAttribPointer(call.GetAttribute(C4LRA_LightTexCoord), 2, GL_FLOAT, GL_FALSE, 0, reinterpret_cast<const uint8_t*>(16 * sizeof(float)));
	}

	// Do the blit
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

	// Reset state
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

}

#endif // #ifndef USE_CONSOLE
