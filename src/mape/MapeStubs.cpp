/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 * Copyright (c) 2013-2026, The OpenClonk Team and contributors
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

/* Minimal engine stubs and log capture for standalone mape. */

#include "C4Include.h"
#include "game/C4Game.h"

#include <array>
#include <cstdarg>
#include <string>

#include "control/C4GameControl.h"
#include "control/C4GameParameters.h"
#include "control/C4RoundResults.h"
#include "control/C4Record.h"
#include "graphics/C4Draw.h"
#include "graphics/C4Facet.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/CSurface8.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Material.h"
#include "landscape/C4PXS.h"
#include "landscape/C4Sky.h"
#include "landscape/C4Texture.h"
#include "landscape/C4TextureShape.h"
#include "lib/C4Log.h"
#include "lib/C4Random.h"
#include "lib/StdMesh.h"
#include "lib/StdMeshLoader.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "script/C4Aul.h"

// C4MapCreatorS2 can emit game recording chunks. The map editor has no recorder.
void AddDbgRec(C4RecordChunkType, const void *, int) {}

namespace MapeLog
{
	namespace
	{
		thread_local std::string first_log;
		thread_local unsigned int n_logs = 0;
	}

	void Clear()
	{
		first_log.clear();
		n_logs = 0;
	}

	const char *GetFirstMessage()
	{
		return first_log.empty() ? nullptr : first_log.c_str();
	}

	unsigned int GetMessageCount()
	{
		return n_logs;
	}
} // namespace MapeLog

bool Log(const char *msg)
{
	if (MapeLog::first_log.empty())
	{
		MapeLog::first_log = msg ? msg : "";
	}
	if (msg && *msg != '\0')
	{
		++MapeLog::n_logs;
	}
	return true;
}

bool DebugLog(const char *strMessage) { return Log(strMessage); }
bool LogFatal(const char *strMessage) { return Log(strMessage); }

#define IMPLEMENT_LOGF(func) \
	bool func(const char *msg, ...) { \
		va_list args; va_start(args, msg); \
		std::string Buf = FormatStringV(msg, args); \
		va_end(args); \
		return Log(Buf.c_str()); \
	}

IMPLEMENT_LOGF(DebugLogF)
IMPLEMENT_LOGF(LogF)
IMPLEMENT_LOGF(LogSilentF)

/* Minimal C4Def / C4DefList implementation for Library_Map */

C4Def::C4Def(C4AulScriptEngine &engine) : C4PropListStatic(engine.GetPropList(), nullptr, nullptr)
{
	Script.SetDef(this);
	assert(engine.GetPropList());
	Graphics.pDef = this;
	Next = nullptr;
	Script.Clear();
}

C4Def::~C4Def()
{
	C4PropList::Clear();
	Script.Clear();
}

C4DefList::C4DefList() : FirstDef(nullptr) {}

C4DefList::~C4DefList()
{
	Clear();
}

void C4DefList::Clear()
{
	while (FirstDef)
	{
		C4Def *out = FirstDef;
		FirstDef = FirstDef->Next;
		delete out;
	}
}

C4Def *C4DefList::ID2Def(C4ID id)
{
	for (C4Def *cdef = FirstDef; cdef != nullptr; cdef = cdef->Next)
	{
		if (cdef->id == id)
			return cdef;
	}
	return nullptr;
}

C4Def *C4DefList::GetByName(const std::string &name)
{
	return ID2Def(C4ID(name));
}

C4Def *C4DefList::GetDef(int iIndex)
{
	int counter = 0;
	for (C4Def *cdef = FirstDef; cdef != nullptr; cdef = cdef->Next)
	{
		if (counter == iIndex)
			return cdef;
		++counter;
	}
	return nullptr;
}

int C4DefList::GetDefCount()
{
	int counter = 0;
	for (C4Def *cdef = FirstDef; cdef != nullptr; cdef = cdef->Next)
		++counter;
	return counter;
}

bool C4DefList::Add(C4Def *def, bool /*fOverload*/)
{
	assert(ID2Def(def->id) == nullptr);
	def->Next = FirstDef;
	FirstDef = def;
	return true;
}

/* Minimal C4Landscape implementation for mape */

struct C4Landscape::P
{
	const C4MaterialMap &materials;
	const C4TextureMap &textures;
	int32_t Pix2Mat[C4M_MaxTexIndex]{}, Pix2Dens[C4M_MaxTexIndex]{}, Pix2Place[C4M_MaxTexIndex]{};
	bool Pix2Light[C4M_MaxTexIndex]{};
	mutable std::array<std::unique_ptr<uint8_t[]>, C4M_MaxTexIndex> BridgeMatConversion;
	int32_t Width = 0, Height = 0;
	std::unique_ptr<CSurface8> Surface8;
};

C4Landscape::C4Landscape(const C4MaterialMap &materials, const C4TextureMap &textures)
	: p(new P{materials, textures}) {}
const C4SystemMaterials &C4Landscape::GetSystemMaterials() const { return p->materials.System; }
C4Landscape::~C4Landscape() {}
C4RandomStream &C4Landscape::GetRandomStream() { return SynchronizedRandom(); }
bool C4Landscape::FindMatSlide(int &, int &, int, int, int) const { return false; }
int32_t C4Landscape::ExtractMaterial(int32_t, int32_t, bool) { return 0; }
bool C4Landscape::InsertMaterial(int32_t, int32_t *, int32_t *, int32_t, int32_t, bool) { return false; }
bool C4Landscape::Incinerate(int32_t, int32_t, int32_t) { return false; }
bool C4Landscape::ClearPix(int32_t, int32_t) { return false; }
void C4Landscape::CheckInstabilityRange(int32_t, int32_t) {}

int32_t C4Landscape::GetDensity(int32_t x, int32_t y) const { return p->Pix2Dens[GetPix(x, y)]; }
int32_t C4Landscape::GetPixDensity(uint8_t byPix) const { return p->Pix2Dens[byPix]; }
C4Real C4Landscape::GetGravity() const { return C4REAL100(20); }
int32_t C4Landscape::GetMat(int32_t x, int32_t y) const { return p->Pix2Mat[GetPix(x, y)]; }

uint8_t C4Landscape::GetPix(int32_t x, int32_t y) const
{
	const auto vehicle = GetSystemMaterials().vehiclePixel;
	if (x < 0 || x >= p->Width) return vehicle;
	if (y < 0 || y >= p->Height) return vehicle;
	return p->Surface8->_GetPix(x, y);
}

int32_t PixCol2Mat(uint8_t pixc)
{
	int32_t iTex = PixCol2Tex(pixc);
	if (!iTex) return MNone;
	const C4TexMapEntry *pTex = C4TextureMap::Active().GetEntry(iTex);
	return pTex ? pTex->GetMaterialIndex() : MNone;
}

void C4Landscape::HandleTexMapUpdate(const C4TextureMap &textures)
{
	for (auto *guard = ActiveGuard::Head; guard; guard = guard->Prev)
		if (guard == &guard->Self->Guard && &guard->Self->p->textures == &textures) guard->Self->UpdatePixMaps();
}

void C4Landscape::UpdatePixMaps()
{
	for (int32_t i = 0; i < C4M_MaxTexIndex; ++i)
	{
		const auto texture = PixCol2Tex(i);
		const auto *entry = texture ? p->textures.GetEntry(texture) : nullptr;
		const auto *material = entry ? entry->GetMaterial() : nullptr;
		p->Pix2Mat[i] = entry ? entry->GetMaterialIndex() : MNone;
		p->Pix2Dens[i] = material ? material->Density : 0;
		p->Pix2Place[i] = material ? material->Placement : 0;
		p->Pix2Light[i] = material && material->Light > 0;
	}
	p->Pix2Place[0] = 0;
	std::fill(p->BridgeMatConversion.begin(), p->BridgeMatConversion.end(), nullptr);
}

/* Unused engine stubs */

StdMesh::~StdMesh() {}

class C4SoundInstance *StartSoundEffectAt(const char *, int32_t, int32_t, int32_t, int32_t, int32_t, class C4SoundModifier *) { return nullptr; }

C4Facet::C4Facet() {}
void C4Facet::Set(C4Surface *, float, float, float, float) {}

class CStdGLCtx {};

C4Surface::C4Surface() {}
C4Surface::~C4Surface() {}
bool C4Surface::Read(CStdStream &, const char *, int) { return false; }
bool C4Surface::CreateFromPixels(int, int, int, const uint32_t *) { return false; }
bool C4Surface::Lock() { return false; }
bool C4Surface::Unlock() { return false; }
uint32_t C4Surface::GetPixDw(int, int, bool) { return 0; }

uint32_t C4DecodedImage::ComputeAverageColor() const { return 0; }
uint64_t C4DecodedImage::ComputePixelFingerprint() const { return 0; }

void C4MaterialTextureCache::SetEnabled(bool) {}
bool C4MaterialTextureCache::IsEnabled() { return false; }
void C4MaterialTextureCache::SetPaused(bool) {}
void C4MaterialTextureCache::PrewarmDirectoryAsync(const char *) {}
bool C4MaterialTextureCache::IsTrackedDir(const char *) { return false; }
bool C4MaterialTextureCache::HasPrewarmedDir(const char *) { return false; }
bool C4MaterialTextureCache::GetFileStamp(const char *, uint64_t &, int64_t &) { return false; }
bool C4MaterialTextureCache::TryGet(const std::string &, C4CachedMaterialTexture &) { return false; }
void C4MaterialTextureCache::Store(const std::string &, C4CachedMaterialTexture) {}
void C4MaterialTextureCache::ClearSurfaces() {}
void C4MaterialTextureCache::Shutdown() {}

struct C4ImagePreloader::Impl {};
C4ImagePreloader::C4ImagePreloader() = default;
C4ImagePreloader::~C4ImagePreloader() = default;
void C4ImagePreloader::EnqueueDirectoryTree(const char *) {}
void C4ImagePreloader::EnqueueDirectoryTreeAsync(const char *) {}
void C4ImagePreloader::EnqueueGroupImages(C4Group &) {}
void C4ImagePreloader::EnqueueMemory(const std::string &, StdBuf, std::string) {}
bool C4ImagePreloader::Take(const std::string &, C4DecodedImage &) { return false; }
void C4ImagePreloader::MarkConsumed(const std::string &) {}
bool C4ImagePreloader::CanPreload() { return false; }
C4ImagePreloader *C4ImagePreloader::GetActive() { return nullptr; }
bool C4ImagePreloader::TryTakeActive(const std::string &, C4DecodedImage &) { return false; }
std::string C4ImagePreloader::MakeKey(const std::string &, const char *) { return {}; }

C4TexRef::~C4TexRef() {}

C4Pattern::C4Pattern() {}
void C4Pattern::Clear() {}
bool C4Pattern::Set(C4Surface *, int) { return false; }
bool C4Pattern::SetFromPixels(C4Surface *, int, std::shared_ptr<const C4SharedPixels>, const uint32_t *) { return false; }
uint32_t C4Pattern::PatternClr(unsigned int, unsigned int) const { return 0; }
C4Pattern &C4Pattern::operator=(C4Pattern const &) { return *this; }

int32_t C4IDList::GetIDCount(C4ID, int32_t) const { return 0; }
bool C4IDList::SetIDCount(C4ID, int32_t, bool) { return false; }
void C4IDList::CompileFunc(StdCompiler *, bool) {}

C4DefGraphics::C4DefGraphics(C4Def *) {}
C4DefGraphics::~C4DefGraphics() {}
void C4DefGraphics::Clear() {}

void C4DefList::SortByPriority() {}
void C4DefList::CallEveryDefinition() {}
void C4DefList::ResetIncludeDependencies() {}
bool C4DefList::DrawFontImage(const char *, C4Facet &, C4DrawTransform *) { return false; }
float C4DefList::GetFontImageAspect(const char *) { return -1.0f; }

void C4Sky::Default() {}
C4Sky::~C4Sky() {}

C4PXSSystem::C4PXSSystem() {}
C4PXSSystem::~C4PXSSystem() {}
bool C4PXSSystem::Create(const C4MaterialMap &, int, C4Real, C4Real, C4Real, C4Real) { return false; }

bool C4TextureShape::Load(C4Group &, const char *, int32_t, int32_t) { return true; }

C4Shader::C4Shader() {}
C4Shader::~C4Shader() {}
