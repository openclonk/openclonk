/*
 * mape - C4 Landscape.txt editor
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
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

#include "script/C4Aul.h"
#include "script/C4AulDebug.h"
#include "control/C4GameControl.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "graphics/C4Facet.h"
#include "object/C4GameObjects.h"
#include "control/C4GameParameters.h"
#include "graphics/C4GraphicsResource.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4PXS.h"
#include "control/C4Record.h"
#include "control/C4RoundResults.h"
#include "landscape/C4TextureShape.h"
#include "landscape/C4Sky.h"
#include "graphics/C4Draw.h"

/* This file implements stubs for the parts of the engine that are not used
 * by mape. */

C4Landscape Landscape;
C4PXSSystem PXS;

class C4SoundInstance *StartSoundEffectAt(const char *, int32_t, int32_t, int32_t, int32_t, int32_t, class C4SoundModifier *) { return nullptr; }

C4Facet::C4Facet() {}
void C4Facet::Set(C4Surface*, float, float, float, float) {}

C4Surface::C4Surface() {}
C4Surface::~C4Surface() {}
bool C4Surface::Read(CStdStream &, const char *, int) { return false; }
bool C4Surface::CreateFromPixels(int, int, int, const uint32_t *) { return false; }
bool C4Surface::Lock() { return false; }
bool C4Surface::Unlock() { return false; }
uint32_t C4Surface::GetPixDw(int iX, int iY, bool fApplyModulation) { return 0; }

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
C4Pattern& C4Pattern::operator=(C4Pattern const&) { return *this; }

C4IDList::C4IDList() {}
C4IDList::~C4IDList() {}
void C4IDList::Default() {}
void C4IDList::Clear() {}
C4IDList& C4IDList::operator=(C4IDList const&) { return *this; }
bool C4IDList::operator==(const C4IDList&) const { return false; }
int32_t C4IDList::GetIDCount(C4ID, int32_t) const { return 0; }
bool C4IDList::SetIDCount(C4ID, int32_t, bool) { return false; }
void C4IDList::CompileFunc(StdCompiler *, bool) {}
C4IDListChunk::C4IDListChunk() {}
C4IDListChunk::~C4IDListChunk() {}

C4DefGraphics::C4DefGraphics(C4Def*) {}
void C4DefGraphics::Clear() {}

void C4DefList::SortByPriority() {}
void C4DefList::CallEveryDefinition() {}
void C4DefList::ResetIncludeDependencies() {}
bool C4DefList::DrawFontImage(const char* szImageTag, C4Facet& rTarget, C4DrawTransform* pTransform) { return false; }
float C4DefList::GetFontImageAspect(const char* szImageTag) { return -1.0f; }

void C4Sky::Default() {}
C4Sky::~C4Sky() {}

C4PXSSystem::C4PXSSystem() {}
C4PXSSystem::~C4PXSSystem() {}
bool C4PXSSystem::Create(int, C4Real, C4Real, C4Real, C4Real) { return false; }

bool C4TextureShape::Load(C4Group &group, const char *filename, int32_t base_tex_wdt, int32_t base_tex_hgt) { return true; }

C4Shader::C4Shader() {}
C4Shader::~C4Shader() {}
