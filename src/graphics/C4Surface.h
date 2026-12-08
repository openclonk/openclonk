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
// a wrapper class to DirectDraw surfaces

#ifndef INC_StdSurface2
#define INC_StdSurface2

#include "lib/C4Rect.h"
#include "lib/StdBuf.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>

// blitting modes
#define C4GFXBLIT_NORMAL          0 // regular blit
#define C4GFXBLIT_ADDITIVE        1 // all blits additive
#define C4GFXBLIT_MOD2            2 // additive color modulation
#define C4GFXBLIT_CLRSFC_OWNCLR   4 // do not apply global modulation to ColorByOwner-surface
#define C4GFXBLIT_CLRSFC_MOD2     8 // additive color modulation for ClrByOwner-surface
#define C4GFXBLIT_WIREFRAME      16 // draws a mesh as wireframe

#define C4GFXBLIT_ALL            31 // bist mask covering all blit modes
#define C4GFXBLIT_NOADD          30 // bit mask covering all blit modes except additive

#define C4GFXBLIT_CUSTOM        128 // custom blitting mode - ignored by gfx system
#define C4GFXBLIT_PARENT        256 // blitting mode inherited by parent - ignored by gfx system

// bit depth for emulated surfaces
#define C4GFX_NOGFX_CLRDEPTH      24

const int ALeft=0,ACenter=1,ARight=2;

class CStdGL;
class CStdGLCtx;

const int C4SF_Tileable = 1;
const int C4SF_MipMap   = 2;
const int C4SF_Unlocked = 4;
// Written with LockForUpdate; terrain tiles are regenerated on cache misses.
const int C4SF_Streamed = 8;

// Read a framebuffer row into the BGR(A) byte order used by CPNGFile.
void C4ReadFramebufferBGRRow(int x, int y, int width, void *pixels, bool alpha = false);

class C4Surface
{
private:
	C4Surface(const C4Surface &cpy) = delete;
	C4Surface &operator = (const C4Surface &rCpy) = delete;

public:
	C4Surface();
	~C4Surface();
	C4Surface(int iWdt, int iHgt, int iFlags); // create new surface and init it
	C4Surface(C4AbstractApp * pApp, C4Window * pWindow); // create new surface for a window
public:
	int Wdt,Hgt; // size of surface
	int Scale; // scale of image; divide coordinates by this value to get the "original" image size
	// If set (>0), Load picks the smallest high-resolution version (Name.N.png) with N >= this value
	// instead of the largest one, and the plain image if it is enough. Used for GUI graphics, which are
	// drawn at the UI scale: downscaling a much larger image only costs memory and sharpness.
	static int PreferredScale;
	int PrimarySurfaceLockPitch; std::unique_ptr<uint8_t[]> PrimarySurfaceLockBits; // lock data if primary surface is locked
	int iTexSize; // size of textures
	int ClipX,ClipY,ClipX2,ClipY2;
	bool fIsBackground{false}; // background surfaces fill unused pixels with black, rather than transparency - must be set prior to loading
#ifdef _DEBUG
	unsigned int dbg_idx;
#endif
	unsigned int Format{0};                // used color format in textures
	std::unique_ptr<CStdGLCtx> pCtx;
	std::unique_ptr<C4TexRef> texture;
	C4Surface *pMainSfc;          // main surface for simple ColorByOwner-surfaces
	C4Surface *pNormalSfc;        // normal map; can be nullptr
	uint32_t ClrByOwnerClr;          // current color to be used for ColorByOwner-blits

	void MoveFrom(C4Surface *psfcFrom); // grab data from other surface - invalidates other surface
	bool IsRenderTarget();        // surface can be used as a render target?
protected:
	C4Window * pWindow;
	int Locked;
	bool Attached;
	bool fPrimary;

public:
	void SetBackground() { fIsBackground = true; }
	int IsLocked() const { return Locked; }
	// Note: This uses partial locks, anything but SetPixDw and Unlock is undefined afterwards until unlock.
	void ClearBoxDw(int iX, int iY, int iWdt, int iHgt);
	bool Unlock();
	bool Lock();
	uint32_t GetPixDw(int iX, int iY, bool fApplyModulation);  // get 32bit-px
	bool IsPixTransparent(int iX, int iY);  // is pixel's alpha value <= 0x7f?
	bool SetPixDw(int iX, int iY, uint32_t dwCol);       // set pix in surface only
	bool BltPix(int iX, int iY, C4Surface *sfcSource, int iSrcX, int iSrcY, bool fTransparency); // blit pixel from source to this surface (assumes clipped coordinates!)
	bool Create(int iWdt, int iHgt, int iFlags = 0);
	bool CreateFromPixels(int iWdt, int iHgt, int iFlags, const uint32_t *pPixels);
	bool Copy(C4Surface &fromSfc);
	bool CreateColorByOwner(C4Surface *pBySurface);  // create ColorByOwner-surface
	bool SetAsClrByOwnerOf(C4Surface *pOfSurface);   // assume that ColorByOwner-surface has been created, and just assign it; fails if the size doesn't match
	bool CreatePrimaryGLTextures();                 // create primary textures from back buffer
	// Only for surfaces which map to a window
	bool UpdateSize(int wdt, int hgt);
	bool PageFlip(C4Rect *pSrcRt=nullptr, C4Rect *pDstRt=nullptr);

	void Clear();
	void Default();
	void Clip(int iX, int iY, int iX2, int iY2);
	void NoClip();

	// In C4SurfaceLoaders.cpp
	bool LoadAny(C4Group &hGroup, const char *szFilename, bool fOwnPal, bool fNoErrIfNotFound, int iFlags);
	bool LoadAny(C4GroupSet &hGroupset, const char *szFilename, bool fOwnPal, bool fNoErrIfNotFound, int iFlags);
	bool Load(C4Group &hGroup, const char *szFilename, bool fOwnPal, bool fNoErrIfNotFound, int iFlags);
	bool Save(C4Group &hGroup, const char *szFilename);
	bool SavePNG(C4Group &hGroup, const char *szFilename, bool fSaveAlpha=true, bool fSaveOverlayOnly=false);
	bool SavePNG(const char *szFilename, bool fSaveAlpha, bool fSaveOverlayOnly, bool use_background_thread);
	bool Read(CStdStream &hGroup, const char * extension, int iFlags);
	bool ReadPNG(CStdStream &hGroup, int iFlags);
	bool ReadJPEG(CStdStream &hGroup, int iFlags);
	bool ReadBMP(CStdStream &hGroup, int iFlags);

	static bool DecodeImageFromMemory(const uint8_t *pData, size_t iSize, const char *szExt, struct C4DecodedImage &rOut);
	static bool DecodeImageFromFile(const char *szPath, const char *szExt, struct C4DecodedImage &rOut);

	bool AttachPalette();
	bool GetSurfaceSize(int &irX, int &irY); // get surface size
	void SetClr(uint32_t toClr) { ClrByOwnerClr=toClr; }
	uint32_t GetClr() { return ClrByOwnerClr; }
private:
	void MapBytes(uint8_t *bpMap);
	bool ReadBytes(uint8_t **lpbpData, void *bpTarget, int iSize);
	
	friend class C4Draw;
	friend class C4Pattern;
	friend class CStdGL;
};

typedef struct _LOCKED_RECT
{
	int                                  Pitch;
	std::unique_ptr<unsigned char[]>     pBits;
} LOCKED_RECT;

// one texture encapsulation
class C4TexRef
{
public:
	LOCKED_RECT texLock;   // current lock-data
	unsigned int texName{0};
	int iSizeX;
	int iSizeY;
	bool fIntLock;    // if set, texref is locked internally only
	int iFlags;
	C4Rect LockSize;

	C4TexRef(int iSizeX, int iSizeY, int iFlags, const void *initial_pixels = nullptr);   // create texture with given size
	~C4TexRef();           // release texture
	bool Lock();          // lock texture
						  // Lock a part of the rect, discarding the content
						  // Note: Calling Lock afterwards without an Unlock first is undefined
	bool LockForUpdate(C4Rect &rtUpdate);
	void Unlock();        // unlock texture
	bool ClearRect(C4Rect &rtClear); // clear rect in texture to transparent
	bool FillBlack(); // fill complete texture in black
	void SetPix(int iX, int iY, uint32_t v)
	{
		*((uint32_t *)(((uint8_t *)texLock.pBits.get()) + (iY - LockSize.y) * texLock.Pitch + (iX - LockSize.x) * 4)) = v;
	}
private:
	// CPU shadow buffer used on GLES/WebGL where glGetTexImage is unavailable.
	// C4TexRef pixels use the engine's packed ARGB representation.
	std::unique_ptr<unsigned char[]> pixelShadow;
	void CreateTexture(const void *initial_pixels = nullptr);
	friend class C4TexMgr;
};

struct C4DecodedImage
{
	int Wdt{0};
	int Hgt{0};
	std::unique_ptr<uint32_t[]> Pixels;
	uint32_t ComputeAverageColor() const;
	uint64_t ComputePixelFingerprint() const;
};

struct C4SharedPixels
{
	std::unique_ptr<uint32_t[]> Data;
};

struct C4CachedMaterialTexture
{
	int Wdt{0};
	int Hgt{0};
	uint32_t AvgColor{0};
	uint64_t Fingerprint{0};
	std::string SourcePath;
	uint64_t FileSize{0};
	int64_t FileMtime{0};
	std::shared_ptr<const C4SharedPixels> Pixels;
	std::shared_ptr<C4Surface> Surface;
};

// Persistent cache for immutable unpacked Material.ocg decoded pixels and uploaded surfaces across rounds.
// Pre-warmed in the background during main menu; surfaces cleared on GL context teardown.
class C4MaterialTextureCache
{
public:
	static void SetEnabled(bool enabled);
	static bool IsEnabled();
	static void SetPaused(bool paused);
	static void PrewarmDirectoryAsync(const char *szDir);
	static bool IsTrackedDir(const char *szDir);
	static bool HasPrewarmedDir(const char *szDir);
	static bool GetFileStamp(const char *path, uint64_t &out_size, int64_t &out_mtime);
	static bool TryGet(const std::string &key, C4CachedMaterialTexture &rOut);
	static void Store(const std::string &key, C4CachedMaterialTexture entry);
	static void ClearSurfaces();
	static void Shutdown();
};

// Scoped parallel CPU image pre-decoder (PNG/JPEG) used during Def and Material loading.
// Workers never call OpenGL or touch C4Group; decoded RGBA pixels are uploaded on the main thread.
class C4ImagePreloader
{
public:
	C4ImagePreloader();
	~C4ImagePreloader();
	C4ImagePreloader(const C4ImagePreloader &) = delete;
	C4ImagePreloader &operator=(const C4ImagePreloader &) = delete;

	void EnqueueDirectoryTree(const char *szRootDir);
	void EnqueueDirectoryTreeAsync(const char *szRootDir);
	void EnqueueGroupImages(C4Group &hGroup);
	void EnqueueMemory(const std::string &key, StdBuf raw_bytes, std::string ext);
	bool Take(const std::string &key, C4DecodedImage &rOut);
	void MarkConsumed(const std::string &key);

	static bool CanPreload();
	static C4ImagePreloader *GetActive();
	static bool TryTakeActive(const std::string &key, C4DecodedImage &rOut);
	static std::string MakeKey(const std::string &group_full_name, const char *entry_name);

private:
	struct Impl;
	std::unique_ptr<Impl> p;
	C4ImagePreloader *pPrevActive{nullptr};
};

// texture management
class C4TexMgr
{
public:
	std::list<C4TexRef *> Textures;

public:
	C4TexMgr();    // ctor
	~C4TexMgr();   // dtor

	void RegTex(C4TexRef *pTex);
	void UnregTex(C4TexRef *pTex);

	void IntLock();   // do an internal lock
	void IntUnlock(); // undo internal lock
};

#endif
