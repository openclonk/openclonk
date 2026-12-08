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

/* Handles the sound bank and plays effects using DSoundX */

#include "C4Include.h"
#include "config/C4Config.h"
#include "config/C4Reloc.h"
#include "platform/C4SoundSystem.h"

#include "lib/C4Random.h"
#include "game/C4Application.h"
#include "game/C4Viewport.h"
#include "object/C4Object.h"
#include "platform/C4SoundIncludes.h"
#include "platform/C4SoundInstance.h"
#include "platform/C4SoundLoaders.h"
#include <algorithm>
#include <cctype>

static std::string NormalizeSoundKey(const char *szName)
{
	std::string key;
	if (!szName) return key;
	key.reserve(std::strlen(szName));
	for (const unsigned char *p = reinterpret_cast<const unsigned char *>(szName); *p; ++p)
		key.push_back(static_cast<char>(std::tolower(*p)));
	return key;
}

C4SoundSystem::C4SoundSystem() = default;

C4SoundSystem::~C4SoundSystem() = default;

bool C4SoundSystem::Init()
{
	if (!C4Application::Instance().MusicSystem.MODInitialized &&
	    !C4Application::Instance().MusicSystem.InitializeMOD())
		return false;

	// Might be reinitialisation
	ClearEffects();
	// (re)init EFX
	Modifiers.Init();
	// Open sound file
	if (!SoundFile.IsOpen())
		if (!C4Application::Instance().Reloc.Open(SoundFile, C4CFN_Sound)) return false;
	// Load static sound from Sound.ocg
	LoadEffects(SoundFile, nullptr, false);
	initialized = true;
	return true;
}

void C4SoundSystem::Clear()
{
	initialized = false;
	ClearEffects();
	Modifiers.Clear();
	// Close sound file
	SoundFile.Close();
}

void C4SoundSystem::ClearEffects()
{
	// Clear sound bank
	EffectsByName.clear();
	C4SoundEffect *csfx,*next;
	for (csfx=FirstSound; csfx; csfx=next)
	{
		next=csfx->Next;
		delete csfx;
	}
	FirstSound=nullptr;
}

void C4SoundSystem::Execute()
{
#if AUDIO_TK == AUDIO_TK_OPENAL
	C4Application::Instance().MusicSystem.SelectContext();
#endif
	C4SoundEffect *csfx;
	for (csfx=FirstSound; csfx; csfx=csfx->Next)
	{
		// Instance removal check
		csfx->Execute();
	}
}

C4SoundEffect* C4SoundSystem::GetEffect(const char *szSndName)
{
	// Remember wildcards before adding .* extension - if there are 2 versions with different file extensions, play the last added
	bool bRandomSound = IsWildcardString(szSndName);
	// Evaluate sound name
	std::string szName(szSndName ? szSndName : "");
	// Any extension accepted
	DefaultExtension(&szName,"*");
	// Play nth Sound. Standard: 1
	int32_t iNumber = 1;
	// Sound with a wildcard: determine number of available matches
	if (bRandomSound)
	{
		iNumber = 0;
		// Count matching sounds (skip effects whose lazy decode failed)
		for (C4SoundEffect *pSfx=FirstSound; pSfx; pSfx=pSfx->Next)
			if (!pSfx->IsLazyFailed() && WildcardMatch(szName.c_str(),pSfx->Name.c_str()))
				++iNumber;
		// Nothing found? Abort
		if(iNumber == 0)
			return nullptr;
		iNumber=UnsyncedRandom(iNumber)+1;
	}
	// Find requested sound effect in bank
	C4SoundEffect *pSfx;
	for (pSfx=FirstSound; pSfx; pSfx=pSfx->Next)
		if (!pSfx->IsLazyFailed() && WildcardMatch(szName.c_str(),pSfx->Name.c_str()))
			if(!--iNumber)
				break;
	return pSfx; // Is still nullptr if nothing is found
}

C4SoundInstance *C4SoundSystem::NewEffect(const char *szSndName, bool fLoop, int32_t iVolume, C4Object *pObj, int32_t iCustomFalloffDistance, int32_t iPitch, C4SoundModifier *modifier)
{
	// Sound not active
	if (!initialized || !C4Config::Active().Sound.RXSound) return nullptr;
	// Get sound
	C4SoundEffect *csfx;
	if (!(csfx = GetEffect(szSndName)))
	{
		// Warn about missing or incorrectly spelled sound to allow finding mistakes earlier.
		DebugLogF("Warning: could not find sound matching '%s'", szSndName);
		return nullptr;
	}
	// Play
	return csfx->New(fLoop, iVolume, pObj, iCustomFalloffDistance, iPitch, modifier);
}

C4SoundInstance *C4SoundSystem::FindInstance(const char *szSndName, C4Object *pObj)
{
	// Evaluate sound name (see GetEffect)
	std::string szName(szSndName ? szSndName : "");
	DefaultExtension(&szName,"*");
	// Find an effect with a matching instance
	for (C4SoundEffect *csfx = FirstSound; csfx; csfx = csfx->Next)
		if (WildcardMatch(szName.c_str(), csfx->Name.c_str()))
		{
			C4SoundInstance *pInst = csfx->GetInstance(pObj);
			if (pInst) return pInst;
		}
	return nullptr;
}

// LoadEffects will load all sound effects of all known sound types (i.e. *.wav and *.ogg) as defined in C4CFN_SoundFiles

int32_t C4SoundSystem::LoadEffects(C4Group &hGroup, const char *namespace_prefix, bool group_is_root)
{
	// Local definition sounds: If there is a Sound.ocg in the group, load the sound from there
	if(group_is_root && hGroup.FindEntry(C4CFN_Sound))
	{
		C4Group g;
		g.OpenAsChild(&hGroup, C4CFN_Sound, false, false);
		return LoadEffects(g, namespace_prefix, false);
	}
	int32_t iNum=0;
	// Collect matching sound files and subgroups in a single archive-order pass so packed
	// C4Groups stream forward once without gzip rewinds across multiple wildcard passes.
	struct PendingEntry
	{
		std::string filename;
		bool is_subgroup;
	};
	std::vector<PendingEntry> entries;
	std::string szFilename;
	hGroup.ResetSearch();
	while (hGroup.FindNextEntry("*", &szFilename))
	{
		if (WildcardListMatch(C4CFN_SoundFiles, szFilename.c_str()))
			entries.push_back({szFilename, false});
		else if (!group_is_root && WildcardMatch(C4CFN_SoundSubgroups, szFilename.c_str()))
			entries.push_back({szFilename, true});
	}
	if (!hGroup.IsPacked())
	{
		// Preserve historical extension-pass precedence (e.g. .wav before .ogg so .ogg wins on same base name)
		auto extRank = [](const PendingEntry &e) -> int {
			if (e.is_subgroup) return 2;
			return SEqualNoCase(GetExtension(e.filename.c_str()), "ogg") ? 1 : 0;
		};
		std::stable_sort(entries.begin(), entries.end(), [&](const PendingEntry &a, const PendingEntry &b) {
			return extRank(a) < extRank(b);
		});
	}
	for (const auto &entry : entries)
	{
		if (!entry.is_subgroup)
		{
			// Create and lazily register effect (decoding deferred to first play)
			auto nsfx = std::make_unique<C4SoundEffect>();
			if (nsfx->LoadLazy(entry.filename.c_str(), hGroup, namespace_prefix))
			{
				// Overload same name effects
				RemoveEffect(nsfx->Name.c_str());
				// Add effect
				C4SoundEffect *raw = nsfx.release();
				raw->Next = FirstSound;
				FirstSound = raw;
				EffectsByName[NormalizeSoundKey(raw->Name.c_str())] = raw;
				iNum++;
			}
			else
			{
				if (C4Config::Active().Sound.RXSound)
					LogF("Warning: could not load sound %s", entry.filename.c_str());
			}
		}
		else
		{
			// Load from subgroup as a sub-namespace
			std::string sub_namespace;
			if (namespace_prefix)
			{
				sub_namespace = namespace_prefix;
				sub_namespace += "::";
			}
			sub_namespace.append(entry.filename, 0, entry.filename.size() - strlen(C4CFN_SoundSubgroups) + 1);
			// load from child group
			C4Group subgroup;
			if (subgroup.OpenAsChild(&hGroup, entry.filename.c_str(), false, false))
			{
				iNum += LoadEffects(subgroup, sub_namespace.c_str(), false);
			}
		}
	}
	return iNum;
}

int32_t C4SoundSystem::RemoveEffect(const char *szFilename)
{
	if (!szFilename) return 0;
	if (!IsWildcardString(szFilename))
	{
		auto it = EffectsByName.find(NormalizeSoundKey(szFilename));
		if (it == EffectsByName.end()) return 0;
		C4SoundEffect *target = it->second;
		EffectsByName.erase(it);
		C4SoundEffect *pPrev = nullptr;
		for (C4SoundEffect *pSfx = FirstSound; pSfx; pPrev = pSfx, pSfx = pSfx->Next)
		{
			if (pSfx == target)
			{
				if (pPrev) pPrev->Next = pSfx->Next;
				else FirstSound = pSfx->Next;
				delete pSfx;
				return 1;
			}
		}
		return 0;
	}
	int32_t iResult=0;
	C4SoundEffect *pNext,*pPrev=nullptr;
	for (C4SoundEffect *pSfx=FirstSound; pSfx; pSfx=pNext)
	{
		pNext=pSfx->Next;
		if (WildcardMatch(szFilename,pSfx->Name.c_str()))
		{
			EffectsByName.erase(NormalizeSoundKey(pSfx->Name.c_str()));
			delete pSfx;
			if (pPrev) pPrev->Next=pNext;
			else FirstSound=pNext;
			iResult++;
		}
		else
			pPrev=pSfx;
	}
	return iResult;
}

void C4SoundSystem::ClearPointers(C4Object *pObj)
{
	for (C4SoundEffect *pEff=FirstSound; pEff; pEff=pEff->Next)
		pEff->ClearPointers(pObj);
}

C4SoundInstance *C4SoundSystem::GetFirstInstance() const
{
	// Return by searching through effect linked list.
	for (C4SoundEffect *pSfx = FirstSound; pSfx; pSfx = pSfx->Next)
		if (pSfx->FirstInst) return pSfx->FirstInst;
	return nullptr;
}

C4SoundInstance *C4SoundSystem::GetNextInstance(C4SoundInstance *prev) const
{
	// Return by searching through instance linked list and parent linked list of effects
	assert(prev && prev->pEffect);
	if (prev->pNext) return prev->pNext;
	for (C4SoundEffect *pSfx = prev->pEffect->Next; pSfx; pSfx = pSfx->Next)
		if (pSfx->FirstInst) return pSfx->FirstInst;
	return nullptr;
}

C4SoundInstance *StartSoundEffect(const char *szSndName, bool fLoop, int32_t iVolume, C4Object *pObj, int32_t iCustomFalloffDistance, int32_t iPitch, C4SoundModifier *modifier)
{
	// Sound check
	if (!C4Config::Active().Sound.RXSound) return nullptr;
	// Start new
	return C4Application::Instance().SoundSystem.NewEffect(szSndName, fLoop, iVolume, pObj, iCustomFalloffDistance, iPitch, modifier);
}

C4SoundInstance *StartSoundEffectAt(const char *szSndName, int32_t iX, int32_t iY, int32_t iVolume, int32_t iCustomFallofDistance, int32_t iPitch, C4SoundModifier *modifier)
{
	// Sound check
	if (!C4Config::Active().Sound.RXSound) return nullptr;
	// Create
	C4SoundInstance *pInst = StartSoundEffect(szSndName, false, iVolume, nullptr, iCustomFallofDistance, iPitch, modifier);
	// Set volume by position
	if (pInst) pInst->SetVolumeByPos(iX, iY, iVolume);
	// Return
	return pInst;
}

C4SoundInstance *GetSoundInstance(const char *szSndName, C4Object *pObj)
{
	return C4Application::Instance().SoundSystem.FindInstance(szSndName, pObj);
}

void StopSoundEffect(const char *szSndName, C4Object *pObj)
{
	// Find instance
	C4SoundInstance *pInst = C4Application::Instance().SoundSystem.FindInstance(szSndName, pObj);
	if (!pInst) return;
	// Stop
	pInst->Stop();
}
void SoundLevel(const char *szSndName, C4Object *pObj, int32_t iLevel)
{
	// Sound level zero? Stop
	if (!iLevel) { StopSoundEffect(szSndName, pObj); return; }
	// Find or create instance
	C4SoundInstance *pInst = C4Application::Instance().SoundSystem.FindInstance(szSndName, pObj);
	if (!pInst) pInst = StartSoundEffect(szSndName, true, iLevel, pObj);
	if (!pInst) return;
	// Set volume
	pInst->SetVolume(iLevel);
	pInst->Execute();
}

void SoundPan(const char *szSndName, C4Object *pObj, int32_t iPan)
{
	// Find instance
	C4SoundInstance *pInst = C4Application::Instance().SoundSystem.FindInstance(szSndName, pObj);
	if (!pInst) return;
	// Set pan
	pInst->SetPan(iPan);
	pInst->Execute();
}

void SoundPitch(const char *szSndName, C4Object *pObj, int32_t iPitch)
{
	// Find instance
	C4SoundInstance *pInst = C4Application::Instance().SoundSystem.FindInstance(szSndName, pObj);
	if (!pInst) return;
	// Set pitch
	pInst->SetPitch(iPitch);
	pInst->Execute();
}

void SoundUpdate(C4SoundInstance *pInst, int32_t iLevel, int32_t iPitch)
{
	// Set sound data
	pInst->SetVolume(iLevel);
	pInst->SetPitch(iPitch);
	// Ensure it's reflected in audio engine
	pInst->Execute();
}
