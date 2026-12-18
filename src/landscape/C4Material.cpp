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

/* Material definitions used by the landscape */

#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "c4group/C4Language.h"
#include "landscape/C4Material.h"

#include "c4group/C4Components.h"
#include "c4group/C4Group.h"
#include "editor/C4ToolsDlg.h" // For C4TLS_MatSky...
#include "landscape/C4PXS.h"
#include "landscape/C4Texture.h"
#include "landscape/C4Landscape.h"
#include "lib/C4Random.h"
#include "script/C4Aul.h"
#include "script/C4Effect.h"


// -------------------------------------- C4MaterialReaction


struct ReactionFuncMapEntry { const char *szRFName; C4MaterialReactionFunc pFunc; };

const ReactionFuncMapEntry ReactionFuncMap[] =
{
	{ "Script",  &C4MaterialMap::mrfScript },
	{ "Convert", &C4MaterialMap::mrfConvert},
	{ "Poof",    &C4MaterialMap::mrfPoof },
	{ "Corrode", &C4MaterialMap::mrfCorrode },
	{ "Insert",  &C4MaterialMap::mrfInsert },
	{ nullptr, nullptr }
};


void C4MaterialReaction::CompileFunc(StdCompiler *pComp)
{
	if (pComp->isDeserializer()) pScriptFunc = nullptr;
	// compile reaction func ptr
	std::string sReactionFuncName;
	int32_t i=0; while (ReactionFuncMap[i].szRFName && (ReactionFuncMap[i].pFunc != pFunc)) ++i;
	sReactionFuncName = ReactionFuncMap[i].szRFName ? ReactionFuncMap[i].szRFName : "";
	pComp->Value(mkNamingAdapt(mkParAdapt(sReactionFuncName, StdCompiler::RCT_IdtfAllowEmpty),   "Type",                     std::string() ));
	i=0; while (ReactionFuncMap[i].szRFName && ReactionFuncMap[i].szRFName != sReactionFuncName) ++i;
	pFunc = ReactionFuncMap[i].pFunc;
	// compile the rest
	pComp->Value(mkNamingAdapt(mkParAdapt(TargetSpec, StdCompiler::RCT_All),          "TargetSpec",               std::string() ));
	pComp->Value(mkNamingAdapt(mkParAdapt(ScriptFunc, StdCompiler::RCT_IdtfAllowEmpty),          "ScriptFunc",               std::string() ));
	pComp->Value(mkNamingAdapt(iExecMask,           "ExecMask",                 ~0u             ));
	pComp->Value(mkNamingAdapt(fReverse,            "Reverse",                  false           ));
	pComp->Value(mkNamingAdapt(fInverseSpec,        "InverseSpec",              false           ));
	pComp->Value(mkNamingAdapt(fInsertionCheck,     "CheckSlide",               true            ));
	pComp->Value(mkNamingAdapt(iDepth,              "Depth",                    0               ));
	pComp->Value(mkNamingAdapt(mkParAdapt(sConvertMat, StdCompiler::RCT_IdtfAllowEmpty),         "ConvertMat",               std::string() ));
	pComp->Value(mkNamingAdapt(iCorrosionRate,      "CorrosionRate",            100             ));
}


void C4MaterialReaction::ResolveScriptFuncs(C4AulScriptEngine &scripts, const char *szMatName)
{
	// get script func for script-defined behaviour
	if (pFunc == &C4MaterialMap::mrfScript)
	{
		pScriptFunc = scripts.GetPropList()->GetFunc(this->ScriptFunc.c_str());
		if (!pScriptFunc)
			DebugLogF(R"(Error getting function "%s" for Material reaction of "%s")", this->ScriptFunc.c_str(), szMatName);
	}
	else
		pScriptFunc = nullptr;
}

// -------------------------------------- C4MaterialCore

C4MaterialCore::C4MaterialCore()
{
	Clear();
}

void C4MaterialCore::Clear()
{
	CustomReactionList.clear();
	HitCallback.clear();
	sTextureOverlay.clear();
	sPXSGfx.clear();
	sBlastShiftTo.clear();
	sInMatConvert.clear();
	sInMatConvertTo.clear();
	sBelowTempConvertTo.clear();
	sAboveTempConvertTo.clear();
	Name.clear();
	MapChunkType = C4M_Flat;
	Density = 0;
	Friction = 0;
	DigFree = 0;
	BlastFree = 0;
	Dig2Object = C4ID::None;
	Dig2ObjectRatio = 0;
	Dig2ObjectCollect = 0;
	Blast2Object = C4ID::None;
	Blast2ObjectRatio = 0;
	Blast2PXSRatio = 0;
	Instable = 0;
	MaxAirSpeed = 0;
	MaxSlide = 0;
	WindDrift = 0;
	Inflammable = 0;
	Incendiary = 0;
	Extinguisher = 0;
	Corrosive = 0;
	Corrode = 0;
	Soil = 0;
	Placement = 0;
	Light = 0;
	OverlayType = 0;
	PXSGfxRt.Default();
	PXSGfxSize = 0;
	InMatConvertDepth = 0;
	BelowTempConvert = 0;
	BelowTempConvertDir = 0;
	AboveTempConvert = 0;
	AboveTempConvertDir = 0;
	TempConvStrength = 0;
	MinHeightCount = 0;
	SplashRate=10;
	KeepSinglePixels=false;
	AnimationSpeed = 20;
	LightAngle = 255;
	for (int i = 0; i < 3; i++) {
		LightEmit[i] = 0;
		LightSpot[i] = 16;
	}
	MinShapeOverlap = 25;
}

void C4MaterialCore::Default()
{
	Clear();
}

bool C4MaterialCore::Load(C4Group &hGroup,
                          const char *szEntryName)
{
	std::optional<std::string> Source = hGroup.LoadEntryString(szEntryName);
	if (!Source)
		return false;
	std::string Name = hGroup.GetFullName() + DirSep + szEntryName;
	if (!CompileFromBuf_LogWarn<StdCompilerINIRead>(*this, *Source, Name.c_str()))
		return false;
	// adjust placement, if not specified
	if (!Placement)
	{
		if (DensitySolid(Density))
		{
			Placement=30;
			if (!DigFree) Placement+=20;
			if (!BlastFree) Placement+=10;
		}
		else if (DensityLiquid(Density))
			Placement=10;
		else Placement=5;
	}
	return true;
}

void C4MaterialCore::CompileFunc(StdCompiler *pComp)
{
	assert(pComp->hasNaming());
	if (pComp->isDeserializer()) Clear();
	pComp->Name("Material");
	pComp->Value(mkNamingAdapt(toC4CStrBuf(Name),   "Name",                ""));
	// Material names used to be cut to this length on load; keep that, since
	// savegame enumerations and texture maps refer to materials by name.
	if (pComp->isDeserializer() && Name.size() > C4M_MaxName) Name.resize(C4M_MaxName);

	const StdEnumEntry<C4MaterialCoreShape> Shapes[] =
	{
		{ "Flat",     C4M_Flat },
		{ "TopFlat",  C4M_TopFlat },
		{ "Smooth",   C4M_Smooth },
		{ "Rough",    C4M_Rough },
		{ "Octagon",  C4M_Octagon },
		{ "Smoother", C4M_Smoother },
		{ nullptr, C4M_Flat }
	};
	pComp->Value(mkNamingAdapt(mkEnumAdaptT<uint8_t>(MapChunkType, Shapes),
	                                                "Shape",               C4M_Flat));
	pComp->Value(mkNamingAdapt(Density,             "Density",             0));
	pComp->Value(mkNamingAdapt(Friction,            "Friction",            0));
	pComp->Value(mkNamingAdapt(mkParAdapt(HitCallback, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "HitCallback",         std::string()));
	pComp->Value(mkNamingAdapt(DigFree,             "DigFree",             0));
	pComp->Value(mkNamingAdapt(BlastFree,           "BlastFree",           0));
	pComp->Value(mkNamingAdapt(Blast2Object,        "Blast2Object",        C4ID::None));
	pComp->Value(mkNamingAdapt(Dig2Object,          "Dig2Object",          C4ID::None));
	pComp->Value(mkNamingAdapt(Dig2ObjectRatio,     "Dig2ObjectRatio",     0));
	pComp->Value(mkNamingAdapt(Dig2ObjectCollect,   "Dig2ObjectCollect",   0));
	pComp->Value(mkNamingAdapt(Blast2ObjectRatio,   "Blast2ObjectRatio",   0));
	pComp->Value(mkNamingAdapt(Blast2PXSRatio,      "Blast2PXSRatio",      0));
	pComp->Value(mkNamingAdapt(Instable,            "Instable",            0));
	pComp->Value(mkNamingAdapt(MaxAirSpeed,         "MaxAirSpeed",         0));
	pComp->Value(mkNamingAdapt(MaxSlide,            "MaxSlide",            0));
	pComp->Value(mkNamingAdapt(WindDrift,           "WindDrift",           0));
	pComp->Value(mkNamingAdapt(Inflammable,         "Inflammable",         0));
	if (pComp->isDeserializer())
	{
		// The value used to have a wrong spelling ("Incindiary"). If there's
		// no "Incendiary" value, use the wrong spelling instead
		try
		{
			pComp->Value(mkNamingAdapt(Incendiary, "Incendiary"));
		}
		catch (const StdCompiler::NotFoundException &)
		{
			pComp->Value(mkNamingAdapt(Incendiary, "Incindiary", 0));
		}
	}
	else
	{
		// When serializing, write both spellings because some script might be
		// calling GetMaterialVal with the wrong one
		pComp->Value(mkNamingAdapt(Incendiary, "Incendiary"));
		pComp->Value(mkNamingAdapt(Incendiary, "Incindiary"));
	}
	pComp->Value(mkNamingAdapt(Corrode,             "Corrode",             0));
	pComp->Value(mkNamingAdapt(Corrosive,           "Corrosive",           0));
	pComp->Value(mkNamingAdapt(Extinguisher,        "Extinguisher",        0));
	pComp->Value(mkNamingAdapt(Soil,                "Soil",                0));
	pComp->Value(mkNamingAdapt(Placement,           "Placement",           0));
	pComp->Value(mkNamingAdapt(Light,               "Light",               0));
	pComp->Value(mkNamingAdapt(mkParAdapt(sTextureOverlay, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "TextureOverlay",      ""));
	pComp->Value(mkNamingAdapt(OverlayType,         "OverlayType",         0));
	pComp->Value(mkNamingAdapt(mkParAdapt(sPXSGfx, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "PXSGfx",              ""));
	pComp->Value(mkNamingAdapt(PXSGfxRt,            "PXSGfxRt",            TargetRect0));
	pComp->Value(mkNamingAdapt(PXSGfxSize,          "PXSGfxSize",          PXSGfxRt.Wdt));
	pComp->Value(mkNamingAdapt(TempConvStrength,    "TempConvStrength",    0));
	pComp->Value(mkNamingAdapt(mkParAdapt(sBlastShiftTo, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "BlastShiftTo",        ""));
	pComp->Value(mkNamingAdapt(mkParAdapt(sInMatConvert, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "InMatConvert",        ""));
	pComp->Value(mkNamingAdapt(mkParAdapt(sInMatConvertTo, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "InMatConvertTo",      ""));
	pComp->Value(mkNamingAdapt(InMatConvertDepth,   "InMatConvertDepth",   0));
	pComp->Value(mkNamingAdapt(AboveTempConvert,    "AboveTempConvert",    0));
	pComp->Value(mkNamingAdapt(AboveTempConvertDir, "AboveTempConvertDir", 0));
	pComp->Value(mkNamingAdapt(mkParAdapt(sAboveTempConvertTo, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "AboveTempConvertTo",  ""));
	pComp->Value(mkNamingAdapt(BelowTempConvert,    "BelowTempConvert",    0));
	pComp->Value(mkNamingAdapt(BelowTempConvertDir, "BelowTempConvertDir", 0));
	pComp->Value(mkNamingAdapt(mkParAdapt(sBelowTempConvertTo, StdCompiler::RCT_IdtfAllowEmpty),
	                                                "BelowTempConvertTo",  ""));
	pComp->Value(mkNamingAdapt(MinHeightCount,      "MinHeightCount",      0));
	pComp->Value(mkNamingAdapt(SplashRate,          "SplashRate",          10));
	pComp->Value(mkNamingAdapt(KeepSinglePixels,    "KeepSinglePixels",    false));
	pComp->Value(mkNamingAdapt(AnimationSpeed,      "AnimationSpeed",      100));
	pComp->Value(mkNamingAdapt(LightAngle,          "LightAngle",          255));
	pComp->Value(mkNamingAdapt(mkArrayAdaptDM(LightEmit, 0), "LightEmit"));
	pComp->Value(mkNamingAdapt(mkArrayAdaptDM(LightSpot, 16),"LightSpot"));
	pComp->Value(mkNamingAdapt(MinShapeOverlap,     "MinShapeOverlap",     25));
	pComp->NameEnd();
	// material reactions
	pComp->Value(mkNamingAdapt(mkSTLContainerAdapt(CustomReactionList),
	                                                "Reaction",            std::vector<C4MaterialReaction>()));
}


// -------------------------------------- C4Material

C4Material::C4Material()
{
	BlastShiftTo=0;
	InMatConvertTo=MNone;
	BelowTempConvertTo=0;
	AboveTempConvertTo=0;
}

void C4Material::UpdateScriptPointers(C4AulScriptEngine &scripts)
{
	ObjectHitFunc = nullptr;
	if (!HitCallback.empty())
	{
		ObjectHitFunc = scripts.GetPropList()->GetFunc(HitCallback.c_str());
		if (!ObjectHitFunc)
			DebugLogF(R"(Error getting HitCallback "%s" for material "%s")", HitCallback.c_str(), Name.c_str());
	}
	for (auto & i : CustomReactionList)
		i.ResolveScriptFuncs(scripts, Name.c_str());
}


// -------------------------------------- C4MaterialMap


C4MaterialMap::C4MaterialMap(C4AulScriptEngine &scripts, C4PXSSystem *particles)
	: Scripts(scripts), Particles(particles),
	  DefReactConvert(&C4MaterialMap::mrfConvert),
	  DefReactPoof(&C4MaterialMap::mrfPoof),
	  DefReactCorrode(&C4MaterialMap::mrfCorrode),
	  DefReactIncinerate(&C4MaterialMap::mrfIncinerate),
	  DefReactInsert(&C4MaterialMap::mrfInsert)
{
	Default();
}


C4MaterialMap::~C4MaterialMap()
{
	Clear();
}

void C4MaterialMap::Clear()
{
	System = {};
	Map.reset(); Num=0;
	HasObjectHitCallbacks = false;
	ppReactionMap.reset();
}

int32_t C4MaterialMap::Load(C4Group &hGroup)
{
	std::string entryname;

	// Determine number of materials in files
	int32_t mat_num=hGroup.EntryCount(C4CFN_MaterialFiles);

	// Allocate new map
	std::unique_ptr<C4Material[]> pNewMap(new C4Material [mat_num + Num]);

	// Load material cores to map
	hGroup.ResetSearch(); int32_t cnt=0;
	while (hGroup.FindNextEntry(C4CFN_MaterialFiles,&entryname))
	{
		if (cnt >= mat_num) {
			Log("Internal Error: More materials loaded than expected. Make sure your material file names are unique (ignoring case).");
			break;
		}
		// Load mat
		if (!pNewMap[cnt].Load(hGroup,entryname.c_str()))
			{ return 0; }
		// A new material?
		if (Get(pNewMap[cnt].Name.c_str()) == MNone)
			cnt++;
	}

	// Take over old materials.
	for (int32_t i = 0; i < Num; i++)
	{
		pNewMap[cnt+i] = Map[i];
	}
	Map = std::move(pNewMap);

	// set material number
	Num+=cnt;

	return cnt;
}

bool C4MaterialMap::HasMaterials(C4Group &hGroup) const
{
	return !!hGroup.EntryCount(C4CFN_MaterialFiles);
}

int32_t C4MaterialMap::Get(const char *szMaterial)
{
	int32_t cnt;
	for (cnt=0; cnt<Num; cnt++)
		if (szMaterial && EqualsNoCase(szMaterial,Map[cnt].Name))
			return cnt;
	return MNone;
}


bool C4MaterialMap::CrossMapMaterials(C4TextureMap &textures, const char* szEarthMaterial) // Called after load
{
	// Check material number
	if (Num > C4MaxMaterial)
		{ LogFatal(LoadResStr("IDS_PRC_TOOMANYMATS")); return false; }
	// build reaction function map
	typedef C4MaterialReaction * C4MaterialReactionPtr;
	ppReactionMap.reset(new C4MaterialReactionPtr[(Num+1)*(Num+1)]);
	for (int32_t iMatPXS=-1; iMatPXS<Num; iMatPXS++)
	{
		C4Material *pMatPXS = (iMatPXS+1) ? Map.get()+iMatPXS : nullptr;
		for (int32_t iMatLS=-1; iMatLS<Num; iMatLS++)
		{
			C4MaterialReaction *pReaction = nullptr;
			C4Material *pMatLS  = ( iMatLS+1) ? Map.get()+ iMatLS : nullptr;
			// natural stuff: material conversion here?
			if (pMatPXS && !pMatPXS->sInMatConvert.empty() && EqualsNoCase(pMatPXS->sInMatConvert, pMatLS ? std::string_view(pMatLS->Name) : C4TLS_MatSky))
				pReaction = &DefReactConvert;
			// non-sky reactions
			else if (pMatPXS && pMatLS)
			{
				// incindiary vs extinguisher
				if ((pMatPXS->Incendiary && pMatLS->Extinguisher) || (pMatPXS->Extinguisher && pMatLS->Incendiary))
					pReaction = &DefReactPoof;
				// incindiary vs inflammable
				else if ((pMatPXS->Incendiary && pMatLS->Inflammable) || (pMatPXS->Inflammable && pMatLS->Incendiary))
					pReaction = &DefReactIncinerate;
				// corrosive vs corrode
				else if (pMatPXS->Corrosive && pMatLS->Corrode)
					pReaction = &DefReactCorrode;
				// liquid hitting liquid or solid: Material insertion
				else if (DensityLiquid(pMatPXS->Density) && DensitySemiSolid(pMatLS->Density))
					pReaction = &DefReactInsert;
				// solid hitting solid: Material insertion
				else if (DensitySolid(pMatPXS->Density) && DensitySolid(pMatLS->Density))
					pReaction = &DefReactInsert;
			}
			// assign the function; or nullptr for no reaction
			SetMatReaction(iMatPXS, iMatLS, pReaction);
		}
	}
	// reset max shape size
	max_shape_width=max_shape_height=0;
	// material-specific initialization
	int32_t cnt;
	for (cnt=0; cnt<Num; cnt++)
	{
		C4Material *pMat = Map.get()+cnt;
		const char *szTextureOverlay = nullptr;
		// newgfx: init pattern
		if (!Map[cnt].sTextureOverlay.empty())
			// FIXME: This passes the *length* of the overlay name to GetTexture,
			// which picks the GetTexture(int32_t index) overload. So it checks
			// whether a texture with that index exists, not whether the named
			// texture exists. It has always done this (it used getLength() on a
			// StdStrBuf). Fixing it may change which materials get an overlay
			// and therefore the simulation, so check the checksums when you do.
			if (textures.GetTexture(Map[cnt].sTextureOverlay.size()))
			{
				szTextureOverlay = Map[cnt].sTextureOverlay.c_str();
				// backwards compatibility: if a pattern was specified although the no-pattern flag was set, overwrite that flag
				if (Map[cnt].OverlayType & C4MatOv_None)
				{
					DebugLogF("Error in overlay of material %s: Flag C4MatOv_None ignored because a custom overlay (%s) was specified!", Map[cnt].Name.c_str(), szTextureOverlay);
					Map[cnt].OverlayType &= ~C4MatOv_None;
				}
			}
		// default to first texture in texture map
		int iTexMapIx;
		if (!szTextureOverlay && (iTexMapIx = textures.GetIndex(Map[cnt].Name.c_str(), nullptr, false)))
			szTextureOverlay = textures.GetEntry(iTexMapIx)->GetTextureName();
		// default to smooth
		if (!szTextureOverlay)
			szTextureOverlay = "none";
		// search/create entry in texmap
		Map[cnt].DefaultMatTex = textures.GetIndex(Map[cnt].Name.c_str(), szTextureOverlay, true,
		                         FormatString("DefaultMatTex of mat %s", Map[cnt].Name.c_str()).c_str());
		// init PXS facet
		C4Surface * sfcTexture;
		C4Texture * Texture;
		if (!Map[cnt].sPXSGfx.empty())
			if ((Texture=textures.GetTexture(Map[cnt].sPXSGfx.c_str())))
				if ((sfcTexture=Texture->Surface32.get()))
					Map[cnt].PXSFace.Set(sfcTexture, Map[cnt].PXSGfxRt.x, Map[cnt].PXSGfxRt.y, Map[cnt].PXSGfxRt.Wdt, Map[cnt].PXSGfxRt.Hgt);
		// evaluate reactions for that material
		for (auto & iRCnt : pMat->CustomReactionList)
		{
			C4MaterialReaction *pReact = &iRCnt;
			if (!pReact->sConvertMat.empty()) pReact->iConvertMat = Get(pReact->sConvertMat.c_str()); else pReact->iConvertMat = -1;
			// evaluate target spec
			const int32_t tmat = Get(pReact->TargetSpec.c_str());
			if (tmat != MNone)
			{
				// single material target
				if (pReact->fInverseSpec)
					for (int32_t cnt2=-1; cnt2<Num; cnt2++) {
						if (cnt2!=tmat)
							SetMatReaction(cnt, cnt2, pReact);
						else
							SetMatReaction(cnt, tmat, pReact);
					}
			}
			else if (EqualsNoCase(pReact->TargetSpec, "All"))
			{
				// add to all materials, including sky
				if (!pReact->fInverseSpec) for (int32_t cnt2=-1; cnt2<Num; cnt2++) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Solid"))
			{
				// add to all solid materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (DensitySolid(Map[cnt2].Density) != pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "SemiSolid"))
			{
				// add to all semisolid materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (DensitySemiSolid(Map[cnt2].Density) != pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Background"))
			{
				// add to all BG materials, including sky
				if (!pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Density != pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Sky"))
			{
				// add to sky
				if (!pReact->fInverseSpec)
					SetMatReaction(cnt, -1, pReact);
				else
					for (int32_t cnt2=0; cnt2<Num; cnt2++) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Incendiary") || EqualsNoCase(pReact->TargetSpec, "Incindiary"))
			{
				// add to all incendiary materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Incendiary == pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Extinguisher"))
			{
				// add to all incendiary materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Extinguisher == pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Inflammable"))
			{
				// add to all incendiary materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Inflammable == pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Corrosive"))
			{
				// add to all incendiary materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Corrosive == pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
			else if (EqualsNoCase(pReact->TargetSpec, "Corrode"))
			{
				// add to all incendiary materials
				if (pReact->fInverseSpec) SetMatReaction(cnt, -1, pReact);
				for (int32_t cnt2=0; cnt2<Num; cnt2++) if (!Map[cnt2].Corrode == pReact->fInverseSpec) SetMatReaction(cnt, cnt2, pReact);
			}
		}
	}
	// second loop (DefaultMatTex is needed by GetIndexMatTex)
	for (cnt=0; cnt<Num; cnt++)
	{
		if (!Map[cnt].sBlastShiftTo.empty())
			Map[cnt].BlastShiftTo=textures.GetIndexMatTex(Map[cnt].sBlastShiftTo.c_str(), nullptr, true, FormatString("BlastShiftTo of mat %s", Map[cnt].Name.c_str()).c_str());
		if (!Map[cnt].sInMatConvertTo.empty())
			Map[cnt].InMatConvertTo=Get(Map[cnt].sInMatConvertTo.c_str());
		if (!Map[cnt].sBelowTempConvertTo.empty())
			Map[cnt].BelowTempConvertTo=textures.GetIndexMatTex(Map[cnt].sBelowTempConvertTo.c_str(), nullptr, true, FormatString("BelowTempConvertTo of mat %s", Map[cnt].Name.c_str()).c_str());
		if (!Map[cnt].sAboveTempConvertTo.empty())
			Map[cnt].AboveTempConvertTo=textures.GetIndexMatTex(Map[cnt].sAboveTempConvertTo.c_str(), nullptr, true, FormatString("AboveTempConvertTo of mat %s", Map[cnt].Name.c_str()).c_str());
	}

	// Get hardcoded system material indices
	const C4TexMapEntry* earth_entry = textures.GetEntry(textures.GetIndexMatTex(szEarthMaterial));
	if(!earth_entry)
		{ LogFatal(FormatString(R"(Earth material "%s" not found!)", szEarthMaterial).c_str()); return false; }

	System.vehicle = Get("Vehicle");
	System.halfVehicle = Get("HalfVehicle");
	System.tunnel = Get("Tunnel");
	System.water = Get("Water");
	System.earth = Get(earth_entry->GetMaterialName());
	auto pixel = [this](int32_t mat) -> uint8_t { return mat == MNone ? 0 : Map[mat].DefaultMatTex; };
	System.vehiclePixel = pixel(System.vehicle);
	System.halfVehiclePixel = pixel(System.halfVehicle);
	System.tunnelPixel = pixel(System.tunnel);

	if (System.vehicle == MNone || System.tunnel == MNone)
		{ LogFatal(LoadResStr("IDS_PRC_NOSYSMATS")); return false; }

	return true;
}


void C4MaterialMap::SetMatReaction(int32_t iPXSMat, int32_t iLSMat, C4MaterialReaction *pReact)
{
	// evaluate reaction swap
	if (pReact && pReact->fReverse) std::swap(iPXSMat, iLSMat);
	// set it
	ppReactionMap[(iLSMat+1)*(Num+1) + iPXSMat+1] = pReact;
}

bool C4MaterialMap::SaveEnumeration(C4Group &hGroup)
{
	std::string mapbuf = "[Enumeration]\n";
	for (int32_t cnt=0; cnt<Num; cnt++)
	{
		mapbuf += Map[cnt].Name;
		mapbuf += "\n";
	}
	return hGroup.Add(C4CFN_MatMap,mapbuf,false,true);
}

bool C4MaterialMap::LoadEnumeration(C4Group &hGroup)
{
	// Load enumeration map (from savegame), succeed if not present
	std::optional<std::string> mapbuf = hGroup.LoadEntryString(C4CFN_MatMap);
	if (!mapbuf) return true;

	// Sort material array by enumeration map, fail if some missing
	size_t pos = mapbuf->find("[Enumeration]");
	if (pos == std::string::npos) { return false; }
	const char *csearch = SAdvanceSpace(mapbuf->c_str() + pos + std::strlen("[Enumeration]"));
	int32_t cmat=0;
	while (IsIdentifier(*csearch))
	{
		// Names longer than C4M_MaxName are cut there, as material names are
		size_t len = 0;
		while (len < C4M_MaxName && IsIdentifier(csearch[len])) ++len;
		std::string cmatname(csearch, len);
		if (!SortEnumeration(cmat,cmatname.c_str()))
		{
			// Output error message!
			return false;
		}
		cmat++;
		csearch+=len;
		csearch=SAdvanceSpace(csearch);
	}

	return true;
}

bool C4MaterialMap::SortEnumeration(int32_t iMat, const char *szMatName)
{

	// Not enough materials loaded
	if (iMat>=Num) return false;

	// Find requested mat
	int32_t cmat;
	for (cmat=iMat; cmat<Num; cmat++)
		if (Map[cmat].Name == szMatName)
			break;
	// Not found
	if (cmat>=Num) return false;

	// already the same?
	if (cmat == iMat) return true;

	// Move requested mat to indexed position
	C4Material mswap;
	mswap = Map[iMat];
	Map[iMat] = Map[cmat];
	Map[cmat] = mswap;

	return true;
}

void C4MaterialMap::Default()
{
	Clear();
	max_shape_width=max_shape_height=0;
}

C4MaterialReaction *C4MaterialMap::GetReaction(int32_t iPXSMat, int32_t iLandscapeMat)
{
	// safety
	if (!ppReactionMap) return nullptr;
	if (!Inside<int32_t>(iPXSMat, -1, Num-1)) return nullptr;
	if (!Inside<int32_t>(iLandscapeMat, -1, Num-1)) return nullptr;
	// values OK; get func!
	return GetReactionUnsafe(iPXSMat, iLandscapeMat);
}

void C4MaterialMap::Smoke(int32_t tx, int32_t ty, int32_t level)
{
	// Use scripted function (global func Smoke) to create smoke
	// Caution: This makes engine internal smoking a synced call.
	C4AulParSet pars(tx, ty, level);
	Scripts.GetPropList()->Call(P_Smoke, &pars);
}

bool C4MaterialMap::CheckInsertion(C4Landscape &land, const C4MaterialContact &contact, bool no_slide)
{
	// always manipulating pos/speed here
	if (contact.stopMovement) *contact.stopMovement = true;

	// Move up by up to 3px to account for moving SolidMasks, other material insertions, etc.
	int32_t mdens = std::min(Map[contact.material].Density, C4M_Solid);
	int32_t max_upwards = 3;
	bool was_pushed_upwards = false;
	while (max_upwards-- && (land.GetDensity(contact.x, contact.y) >= mdens))
	{
		--contact.y;
		was_pushed_upwards = true;
	}

	// Rough contact? May splash
	if (contact.yDir > itofix(1))
		if (Map[contact.material].SplashRate && !land.GetRandomStream().Draw(Map[contact.material].SplashRate))
		{
			contact.yDir = -contact.yDir/8;
			contact.xDir = contact.xDir/8 + C4REAL100(land.GetRandomStream().Draw(200) - 100);
			if (contact.yDir) return false;
		}

	// Contact: Stop
	contact.yDir = -land.GetGravity();

	// Incendiary mats smoke on contact even before doing their slide
	if (Map[contact.material].Incendiary)
		if (!land.GetRandomStream().Draw(25))
		{
			Smoke(contact.x, contact.y, 4 + land.GetRandomStream().Draw(3));
		}

	// Move by mat path/slide
	int32_t iSlideX = contact.x, iSlideY = contact.y;
	
	if (!no_slide && land.FindMatSlide(iSlideX,iSlideY,Sign(land.GetGravity()),mdens,Map[contact.material].MaxSlide))
	{
		// Sliding on equal material: Move directly to optimize insertion of rain onto lakes
		// Also move directly when shifted upwards to ensure movement on permamently moving SolidMask
		if (contact.material == contact.targetMaterial || was_pushed_upwards)
		{
			contact.x = iSlideX;
			contact.y = iSlideY;
			contact.xDir = 0;
			if (was_pushed_upwards)
			{
				// When pushed upwards and slide was found into a target position, insert directly to allow additional PXS at same location to solidify in next position in same frame
				if (land.GetDensity(contact.x, contact.y + Sign(land.GetGravity())) >= mdens)
				{
					return true;
				}
			}
			// Continue existing (and fall down next frame)
			return false;
		}
		// Otherwise, just move using xdir/ydir for nice visuals when rain is moving over landscape
		// Accelerate into the direction
		contact.xDir = (contact.xDir * 10 + Sign(iSlideX - contact.x)) / 11 + C4REAL10(land.GetRandomStream().Draw(5)-2);
		// Slide target in range? Move there directly.
		if (Abs(contact.x - iSlideX) <= Abs(fixtoi(contact.xDir)))
		{
			contact.x = iSlideX;
			contact.y = iSlideY;
			if (contact.yDir <= 0) contact.xDir = 0;
		}
		// Continue existance
		return false;
	}
	// insertion OK
	return true;
}

bool C4MaterialMap::React(C4Landscape &land, const C4MaterialContact &contact)
{
	const auto *reaction = GetReactionUnsafe(contact.material, contact.targetMaterial);
	if (!reaction || !reaction->pFunc) return false;
	if (reaction->fUserDefined)
	{
		if (!(reaction->iExecMask & (1u << contact.event))) return false;
		if (reaction->fInsertionCheck && contact.event == meePXSMove && !CheckInsertion(land, contact))
			return false;
	}
	return (this->*reaction->pFunc)(land, *reaction, contact);
}

bool C4MaterialMap::mrfConvert(C4Landscape &land, const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	switch (contact.event)
	{
	case meePXSMove: // PXS movement
		// for hardcoded stuff: only InMatConvert is Snow in Water, which does not have any collision proc
		if (!reaction.fUserDefined) break;
		// user-defined conversions may also convert upon hitting materials
		[[fallthrough]];

	case meePXSPos: // PXS check before movement
	{
		// Check depth
		int32_t iDepth = reaction.fUserDefined ? reaction.iDepth : Map[contact.material].InMatConvertDepth;
		if (!iDepth || land.GetMat(contact.x, contact.y - iDepth) == contact.targetMaterial)
		{
			const int32_t target = reaction.fUserDefined ? reaction.iConvertMat : Map[contact.material].InMatConvertTo;
			return contact.ConvertTo(target, Num);
		}
	}
	break;

	case meeMassMove: // MassMover-movement
		// Conversion-transfer to PXS
		if (Particles)
			Particles->Create(*this, contact.material,itofix(contact.x),itofix(contact.y));
		return true;
	}
	// not handled
	return false;
}

bool C4MaterialMap::mrfPoof(C4Landscape &land, const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	// Water hitting lava may splash, but must not slide.
	if (contact.event == meePXSMove && !reaction.fUserDefined && !CheckInsertion(land, contact, true))
		return false;
	land.ExtractMaterial(contact.targetX, contact.targetY, false);
	if (!land.GetRandomStream().Draw(3)) Smoke(contact.x, contact.y, 3);
	if (!land.GetRandomStream().Draw(3) && PlaySound) PlaySound("Liquids::Pshshsh", contact.x, contact.y);
	return true;
}

bool C4MaterialMap::mrfCorrode(C4Landscape &land, const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	if (contact.event == meePXSPos) return false;
	const bool movingParticle = contact.event == meePXSMove;
	if (movingParticle && !reaction.fUserDefined && !CheckInsertion(land, contact))
		return false;

	// Both material thresholds use the same draw.
	const int roll = land.GetRandomStream().Draw(100);
	const bool corrode = reaction.fUserDefined
		? roll < reaction.iCorrosionRate
		: roll < Map[contact.material].Corrosive && roll < Map[contact.targetMaterial].Corrode;
	if (corrode)
	{
		land.ClearPix(contact.targetX, contact.targetY);
		// Spreading instability from a mass mover would make acid too effective.
		if (movingParticle) land.CheckInstabilityRange(contact.targetX, contact.targetY);
		if (!land.GetRandomStream().Draw(5)) Smoke(contact.x, contact.y, 3 + land.GetRandomStream().Draw(3));
		if (!land.GetRandomStream().Draw(20) && PlaySound) PlaySound("Liquids::Corrode", contact.x, contact.y);
		return true;
	}
	if (!movingParticle) return false;
	land.InsertMaterial(contact.material, &contact.x, &contact.y);
	return true;
}

bool C4MaterialMap::mrfIncinerate(C4Landscape &land, [[maybe_unused]] const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	assert(!reaction.fUserDefined);
	if (contact.event == meePXSMove && !CheckInsertion(land, contact)) return false;
	if (land.Incinerate(contact.x, contact.y, NO_OWNER)) return true;
	if (contact.event != meePXSMove) return false;
	land.InsertMaterial(contact.material, &contact.x, &contact.y);
	return true;
}

bool C4MaterialMap::mrfInsert(C4Landscape &land, const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	if (contact.event != meePXSMove) return false;
	if (!reaction.fUserDefined && !CheckInsertion(land, contact)) return false;
	land.InsertMaterial(contact.material, &contact.x, &contact.y);
	return true;
}

bool C4MaterialMap::mrfScript(C4Landscape &, const C4MaterialReaction &reaction, const C4MaterialContact &contact)
{
	if (!reaction.pScriptFunc) return false;
	const auto velocity = contact.GetScriptVelocity();
	C4AulParSet pars(contact.x, contact.y, contact.targetX, contact.targetY,
	                 velocity.x, velocity.y,
	                 contact.material, contact.targetMaterial, int(contact.event));
	if (!!reaction.pScriptFunc->Exec(nullptr, &pars, false)) return true;

	contact.material = pars[6].getInt();
	contact.ApplyScriptMotion(velocity, pars[0].getInt(), pars[1].getInt(), {pars[4].getInt(), pars[5].getInt()});
	return false;
}

void C4MaterialMap::UpdateScriptPointers()
{
	HasObjectHitCallbacks = false;
	for (int32_t i = 0; i < Num; ++i)
	{
		Map[i].UpdateScriptPointers(Scripts);
		HasObjectHitCallbacks |= Map[i].ObjectHitFunc != nullptr;
	}
}

