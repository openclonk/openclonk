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

/* Functions mapped by C4Script */

#include "C4Include.h"
#include "platform/C4SoundModifiers.h"
#include "lib/StdAdaptors.h"
#include "object/C4Object.h"
#include "config/C4Config.h"
#include "game/C4Game.h"
#include "game/C4Simulation.h"
#include "game/C4SimulationScript.h"
#include "c4group/C4Language.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4GameScript.h"
#include "game/C4Physics.h"

#include "control/C4GameControl.h"
#include "control/C4RoundResults.h"
#include "editor/C4Console.h"
#include "game/C4Application.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Viewport.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4Shader.h"
#include "gui/C4GameMessage.h"
#include "gui/C4MessageInput.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4PXS.h"
#include "landscape/C4Particles.h"
#include "landscape/C4Sky.h"
#include "landscape/C4Texture.h"
#include "landscape/C4Weather.h"
#include "landscape/fow/C4FoW.h"
#include "object/C4Command.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "platform/C4GamePadCon.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"
#include "script/C4AulDefFunc.h"


void MakeAbsCoordinates(C4PropList * _this, int32_t &x, int32_t &y)
{
	C4Object *obj = Object(_this);
	if (obj)
	{
		x += obj->GetX();
		y += obj->GetY();
	}
}

void MakeAbsCoordinates(C4PropList * _this, long &x, long &y)
{
	C4Object *obj = Object(_this);
	if (obj)
	{
		x += obj->GetX();
		y += obj->GetY();
	}
}

C4Effect ** FnGetEffectsFor(C4PropList * target)
{
	if (target)
	{
		if (target == C4AulScriptEngine::Active().GetPropList())
		{
			return &C4AulScriptEngine::Active().pGlobalEffects;
		}
		if (target == C4AulScriptEngine::Active().GameScript.ScenPropList.getPropList())
		{
			return &C4AulScriptEngine::Active().GameScript.pScenarioEffects;
		}
		C4Object * obj = target->GetObject();
		if (!obj)
		{
			throw C4AulExecError("Effect target has to be an object");
		}
		return &obj->pEffects;
	}
	return &C4AulScriptEngine::Active().pGlobalEffects;
}

// undocumented!
static bool FnIncinerateLandscape(C4PropList * _this, long x, long y, long caused_by_plr)
{
	MakeAbsCoordinates(_this, x, y);
	return !!C4Game::Active().Landscape.Incinerate(x, y, caused_by_plr);
}

static void FnSetGravity(C4Landscape &landscape, C4PropList * _this, long gravity)
{
	// Gravity in 1/100 pixel/tick^2
	landscape.SetGravity(C4REAL100(Clamp<long>(gravity, -1000, 1000)));
}

static long FnGetGravity(C4Landscape &landscape, C4PropList * _this)
{
	return fixtoi(landscape.GetGravity() * 100);
}

static C4String *FnGetPlayerName(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr))
	{
		return nullptr;
	}
	return String(players.Get(player_nr)->GetName());
}

static long FnGetPlayerType(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	C4Player *player = players.Get(player_nr);
	if (!player)
	{
		return 0;
	}
	return player->GetType();
}

static long FnGetPlayerColor(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	C4Player *player = players.Get(player_nr);
	return player ? player->ColorDw : 0;
}

// undocumented!
static Nillable<long> FnGetPlrClonkSkin(C4PropList * _this, long player_nr)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (player)
	{
		return player->PrefClonkSkin;
	}
	return C4Void();
}

static Nillable<long> FnGetX(C4PropList * _this, long precision)
{
	if (!Object(_this))
	{
		return C4Void();
	}
	if (!precision)
	{
		precision = 1;
	}
	return fixtoi(Object(_this)->GetFixedX(), precision);
}

static Nillable<long> FnGetY(C4PropList * _this, long precision)
{
	if (!Object(_this))
	{
		return C4Void();
	}
	if (!precision)
	{
		precision = 1;
	}
	return fixtoi(Object(_this)->GetFixedY(), precision);
}

long GetValidOwner(C4PropList * _this, Nillable<long> owner)
{
	if (owner.IsNil())
	{
		if (Object(_this))
		{
			return Object(_this)->Controller;
		}
		else
		{
			return NO_OWNER;
		}
	}
	return owner;
}

void AssignController(C4PropList * _this, C4Object * obj)
{
	// Set initial controller to creating controller, so more complicated cause-effect-chains can be traced back to the causing player
	if (obj && Object(_this) && Object(_this)->Controller > NO_OWNER)
	{
		obj->Controller = Object(_this)->Controller;
	}
}

template<bool centered, bool standalone>
static C4Object *FnCreateObject(C4Simulation &sim, C4PropList *self, C4PropList *type,
                                long x, long y, Nillable<long> owner)
{
	MakeAbsCoordinates(self, x, y);
	const long player = GetValidOwner(self, owner);
	if constexpr (standalone)
	{
		// Definition callbacks run before terrain and object sectors exist.
		if (!sim.Landscape.GetWidth() || (player != NO_OWNER && !sim.Players.Get(player))) return nullptr;
	}
	auto *obj = sim.NewObject(type, Object(self), player, nullptr, x, y, 0,
	                          Fix0, Fix0, Fix0, FullCon, NO_OWNER, centered);
	AssignController(self, obj);
	return obj;
}

static C4Object *FnCreateConstruction(C4PropList * _this,
                                      C4PropList * PropList, long x, long y, Nillable<long> owner,
                                      long completion, bool adjust_terrain, bool check_site)
{
	// Make sure parameters are valid
	if (!PropList || !PropList->GetDef())
	{
		return nullptr;
	}

	// Local object calls override position offset, owner
	MakeAbsCoordinates(_this, x, y);

	// Check site
	if (check_site && !ConstructionCheck(PropList, x, y, Object(_this)))
	{
		return nullptr;
	}

	long set_owner = GetValidOwner(_this, owner);

	// Create site object
	C4Object *obj = C4Game::Active().CreateObjectConstruction(PropList, Object(_this), set_owner, x, y, completion*FullCon/100, adjust_terrain);

	// Set initial controller to creating controller, so more complicated cause-effect-chains can be traced back to the causing player
	AssignController(_this, obj);

	return obj;
}

static C4ValueArray *FnFindConstructionSite(C4PropList * _this, C4PropList * PropList, int32_t abs_x, int32_t abs_y)
{
	// Get def
	C4Def *def;
	if (!(def = PropList->GetDef()))
	{
		return nullptr;
	}
	// Construction check at starting position
	if (ConstructionCheck(PropList, abs_x, abs_y))
	{
		return nullptr;
	}
	// Search for real
	bool result = !!FindConSiteSpot(abs_x, abs_y, def->Shape.Wdt, def->Shape.Hgt, 20);
	if (!result)
	{
		return nullptr;
	}
	auto *array = new C4ValueArray(2);
	array->SetItem(0, C4VInt(abs_x));
	array->SetItem(1, C4VInt(abs_y));
	return array;
}

static bool FnCheckConstructionSite(C4PropList * _this, C4PropList * PropList, int32_t x, int32_t y)
{
	// Make sure parameters are valid
	if (!PropList || !PropList->GetDef())
	{
		return false;
	}

	// Local object calls override position offset, owner
	MakeAbsCoordinates(_this, x, y);

	// Check construction site
	return ConstructionCheck(PropList, x, y);
}

static std::unique_ptr<C4FindObject> CreateCriterionsFromPars(const C4Landscape &land, const C4PlayerList &players, C4Value *parameters, bool allow_sort, const C4Object *context)
{
	std::vector<std::unique_ptr<C4FindObject>> pFOs;
	std::vector<std::unique_ptr<C4SortObject>> pSOs;
	bool has_layer_check = false;
	// Read all parameters
	for (int i = 0; i < C4AUL_MAX_Par; i++)
	{
		C4Value Data = *(parameters++);
		// No data given?
		if (!Data)
		{
			break;
		}
		// Construct
		std::unique_ptr<C4SortObject> pSO;
		std::unique_ptr<C4FindObject> pFO = C4FindObject::CreateByValue(land, players, Data, allow_sort ? &pSO : nullptr, context, &has_layer_check);
		// Add FindObject
		if (pFO)
		{
			pFOs.push_back(std::move(pFO));
		}
		// Add SortObject
		if (pSO)
		{
			pSOs.push_back(std::move(pSO));
		}
	}
	// No criterions?
	if (pFOs.empty())
	{
		return nullptr;
	}
	// Implicit layer check
	if (context && !has_layer_check)
	{
		pFOs.push_back(std::make_unique<C4FindObjectLayer>(context->Layer));
	}
	// create sort criterion
	std::unique_ptr<C4SortObject> pSO;
	if (!pSOs.empty())
	{
		if (pSOs.size() == 1)
		{
			pSO = std::move(pSOs[0]);
		}
		else
		{
			pSO = std::make_unique<C4SortObjectMultiple>(std::move(pSOs));
		}
	}
	// Create search object
	std::unique_ptr<C4FindObject> pFO;
	if (pFOs.size() == 1)
	{
		pFO = std::move(pFOs[0]);
	}
	else
	{
		pFO = std::make_unique<C4FindObjectAnd>(land, std::move(pFOs));
	}
	if (pSO)
	{
		pFO->SetSort(std::move(pSO));
	}
	return pFO;
}

// FindObject, FindObjects and ObjectCount share a variable-length list of
// criteria. Keep the script signature while binding each call to its world.
class ObjectSearchFunction final : public C4AulFunc
{
	C4Simulation &sim;
	C4V_Type result;
	std::array<C4V_Type, C4AUL_MAX_Par> types;

public:
	ObjectSearchFunction(C4Simulation &sim, const char *name, C4V_Type result)
		: C4AulFunc(sim.Scripts.GetPropList(), name), sim(sim), result(result)
	{
		types.fill(C4V_Any);
		types[0] = C4V_Array;
		sim.Scripts.GetPropList()->SetPropertyByS(Name, C4VFunction(this));
	}

	bool GetPublic() const override { return true; }
	const C4V_Type *GetParType() const override { return types.data(); }
	C4V_Type GetRetType() const override { return result; }
	C4Value Exec(C4PropList *self, C4Value *parameters, bool) override
	{
		auto query = CreateCriterionsFromPars(sim.Landscape, sim.Players, parameters, result != C4V_Int, Object(self));
		if (!query) throw C4AulExecError(FormatString("%s: No valid search criterions supplied", GetName()).c_str());
		if (result == C4V_Int) return C4VInt(query->Count(sim.Objects));
		if (result == C4V_Object) return C4VObj(query->Find(sim.Objects));
		return C4VArray(query->FindMany(sim.Objects));
	}
};

static void RegisterObjectSearch(C4Simulation &simulation)
{
	new ObjectSearchFunction(simulation, "FindObject", C4V_Object);
	new ObjectSearchFunction(simulation, "FindObjects", C4V_Array);
	new ObjectSearchFunction(simulation, "ObjectCount", C4V_Int);
}

static bool FnInsertMaterial(C4Landscape &land, C4PropList * _this, long mat, long x, long y, long vx, long vy, C4PropList *insert_position)
{
	MakeAbsCoordinates(_this, x, y);
	int32_t insert_x = x;
	int32_t insert_y = y;
	if (!land.InsertMaterial(mat, &insert_x, &insert_y, vx, vy))
	{
		return false;
	}

	// output insertion position if desired (may be out of landscape range)
	if (insert_position && !insert_position->IsFrozen())
	{
		insert_position->SetProperty(P_X, C4VInt(insert_x));
		insert_position->SetProperty(P_Y, C4VInt(insert_y));
	}
	return true;
}

static bool FnCanInsertMaterial(C4PropList * _this, long mat, long x, long y, C4PropList *insert_position)
{
	MakeAbsCoordinates(_this, x, y);
	int32_t insert_x = x;
	int32_t insert_y = y;
	if (!C4Game::Active().Landscape.InsertMaterial(mat, &insert_x, &insert_y, 0, 0, true))
	{
		return false;
	}

	// output insertion position if desired
	if (insert_position && !insert_position->IsFrozen())
	{
		insert_position->SetProperty(P_X, C4VInt(insert_x));
		insert_position->SetProperty(P_Y, C4VInt(insert_y));
	}
	return true;
}

static bool FnExecutePXS(C4PropList * _this, long frames, C4PropList *callback)
{
	for (long i = 0; i < frames; i++)
	{
		auto &sim = C4Game::Active().Simulation;
		sim.PXS.Execute(sim.Landscape, sim.MaterialMap, sim.Weather);
		if (callback)
		{
			callback->Call(P_Timer, &C4AulParSet(i));
		}
	}
	return true;
}

static long FnGetMaterialCount(C4Simulation &sim, C4PropList * _this, long material_nr, bool real)
{
	if (material_nr < 0 || material_nr >= sim.MaterialMap.Num)
	{
		return -1;
	}
	if (real || !sim.MaterialMap.Map[material_nr].MinHeightCount)
	{
		return sim.Landscape.GetMatCount(material_nr);
	}
	else
	{
		return sim.Landscape.GetEffectiveMatCount(material_nr);
	}
}

static long FnGetMaterial(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return land.GetMat(x, y);
}

static long FnGetBackMaterial(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return land.GetBackMat(x, y);
}

static C4String *GetTextureName(C4TextureMap &textures, int32_t texture_nr)
{
	if (!texture_nr)
	{
		return nullptr;
	}
	// Get material-texture mapping
	const C4TexMapEntry *texture = textures.GetEntry(texture_nr);
	if (!texture)
	{
		return nullptr;
	}
	// Return tex name
	return String(texture->GetTextureName());
}

static C4String *FnGetTexture(C4Simulation &sim, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return GetTextureName(sim.TextureMap, PixCol2Tex(sim.Landscape.GetPix(x, y)));
}

static C4String *FnGetBackTexture(C4Simulation &sim, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return GetTextureName(sim.TextureMap, PixCol2Tex(sim.Landscape.GetBackPix(x, y)));
}

// Note: Might be async in case of 16<->32 bit textures!
static Nillable<long> FnGetAverageTextureColor(C4TextureMap &textures, C4PropList * _this, C4String* texture)
{
	// Safety
	if (!texture)
	{
		return C4Void();
	}
	// Check texture
	std::string texture_name(TextUntil(texture->GetCStr(), '-'));
	C4Texture* Tex = textures.GetTexture(texture_name.c_str());
	if (!Tex)
	{
		return C4Void();
	}
	return Tex->GetAverageColor();
}

static bool FnGBackSolid(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return land.IsSolid(x, y);
}

static bool FnGBackSemiSolid(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return land.IsSemiSolid(x, y);
}

static bool FnGBackLiquid(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return DensityLiquid(land.GetDensity(x, y));
}

static bool FnGBackSky(C4Landscape &land, C4PropList * _this, long x, long y)
{
	MakeAbsCoordinates(_this, x, y);
	return land.GetBackPix(x, y) == 0;
}

static long FnExtractMaterialAmount(C4Landscape &land, C4PropList * _this, long x, long y, long mat, long amount, bool distant_first)
{
	MakeAbsCoordinates(_this, x, y);
	long extracted = 0;
	for (; extracted<amount; extracted++)
	{
		if (land.GetMat(x, y) != mat)
		{
			return extracted;
		}
		if (land.ExtractMaterial(x, y, distant_first) != mat)
		{
			return extracted;
		}
	}
	return extracted;
}

static void FnBlastFree(C4PropList * _this, long iX, long iY, long iLevel, Nillable<long> caused_by_player_nr, Nillable<long> max_density)
{
	if (caused_by_player_nr.IsNil() && Object(_this))
	{
		caused_by_player_nr = Object(_this)->Controller;
	}
	if (max_density.IsNil())
	{
		max_density = C4M_Vehicle;
	}

	C4Game::Active().Landscape.BlastFree(iX, iY, iLevel, caused_by_player_nr, Object(_this), max_density);
}

static bool FnSoundAt(C4PropList * _this, C4String *szSound, long x, long y, Nillable<long> level, Nillable<long> at_player_nr, long custom_falloff_distance, long pitch, C4PropList *modifier_props)
{
	// play here?
	if (!at_player_nr.IsNil())
	{
		// get player to play at
		C4Player *player = C4Game::Active().Players.Get(at_player_nr);
		// not existant? fail
		if (!player)
		{
			return false;
		}
		// network client: don't play here
		// return true for network sync
		if (!player->LocalControl)
		{
			return true;
		}
	}
	// even less than nothing?
	if (level < 0)
	{
		return true;
	}
	// default sound level
	if (level.IsNil() || level > 100)
	{
		level = 100;
	}
	// modifier from prop list
	C4SoundModifier *modifier;
	if (modifier_props)
	{
		modifier = C4Application::Instance().SoundSystem.Modifiers.Get(modifier_props, true);
	}
	else
	{
		modifier = nullptr;
	}
	// target object
	MakeAbsCoordinates(_this, x, y);
	StartSoundEffectAt(FnStringPar(szSound), x, y, level, custom_falloff_distance, pitch, modifier);
	// always return true (network safety!)
	return true;
}

static bool FnSound(C4PropList * _this, C4String *sound, bool global, Nillable<long> level, Nillable<long> at_player_nr, long loop_count, long custom_falloff_distance, long pitch, C4PropList *modifier_props)
{
	// play here?
	if (!at_player_nr.IsNil())
	{
		// get player to play at
		C4Player *player = C4Game::Active().Players.Get(at_player_nr);
		// not existant? fail
		if (!player)
		{
			return false;
		}
		// network client: don't play here
		// return true for network sync
		if (!player->LocalControl)
		{
			return true;
		}
	}
	// even less than nothing?
	if (level < 0) return true;
	// default sound level
	if (level.IsNil() || level>100)
	{
		level = 100;
	}
	// modifier from prop list
	C4SoundModifier *modifier;
	if (modifier_props)
	{
		modifier = C4Application::Instance().SoundSystem.Modifiers.Get(modifier_props, true);
	}
	else
	{
		modifier = nullptr;
	}
	// target object
	C4Object *obj = nullptr;
	if (!global)
	{
		obj = Object(_this);
	}
	// play/stop?
	if (loop_count >= 0)
	{
		// already playing?
		C4SoundInstance *inst = GetSoundInstance(FnStringPar(sound), obj);
		if (inst)
		{
			// then just update parameters
			SoundUpdate(inst, level, pitch);
		}
		else
		{
			// try to play effect
			StartSoundEffect(FnStringPar(sound), !!loop_count, level, obj, custom_falloff_distance, pitch, modifier);
		}
	}
	else
	{
		StopSoundEffect(FnStringPar(sound), obj);
	}
	// always return true (network safety!)
	return true;
}

static bool FnChangeSoundModifier(C4PropList * _this, C4PropList *modifier_props, bool release)
{
	// internal function to be used by sound library: Updates sound modifier
	C4SoundModifier *modifier = C4Application::Instance().SoundSystem.Modifiers.Get(modifier_props, false);
	// modifier not found. May be due to savegame resume.
	// In that case, creation/updates will happen automatically next time Sound() is called
	// always return true for sync safety because the internal C4SoundModifierList is not synchronized
	if (!modifier)
	{
		return true;
	}
	if (release)
	{
		modifier->Release();
	}
	else
	{
		modifier->Update();
	}
	return true;
}

static bool FnSetGlobalSoundModifier(C4PropList * _this, C4PropList *modifier_props, Nillable<long> at_player)
{
	// set modifier to be applied to all future sounds
	if (at_player.IsNil())
	{
		// no player given: Global modifier for all players.
		C4Game::Active().SetGlobalSoundModifier(modifier_props);
	}
	else
	{
		// modifier for all viewports of a player
		C4Player *player = C4Game::Active().Players.Get(at_player);
		if (!player)
		{
			return false;
		}
		player->SetSoundModifier(modifier_props);
	}
	// always true on valid params for sync safety
	return true;
}

static bool FnMusic(C4PropList * _this, C4String *song_name, bool loop, long fade_time_ms, long max_resume_time_ms)
{
	if (max_resume_time_ms < 0)
	{
		return false; // Safety
	}
	bool success;
	if (!song_name)
	{
		success = C4Application::Instance().MusicSystem.Stop();
	}
	else
	{
		success = C4Application::Instance().MusicSystem.Play(FnStringPar(song_name), !!loop, fade_time_ms, double(max_resume_time_ms)/1000.0);
	}
	if (C4Application::Instance().Control.SyncMode())
	{
		return true;
	}
	return success;
}

static long FnMusicLevel(C4PropList * _this, long iLevel)
{
	return C4Application::Instance().MusicSystem.SetGameMusicLevel(iLevel);
}

static long FnSetPlayList(C4PropList * _this, const C4Value & playlist_data, Nillable<long> at_player_nr, bool force_switch, long fade_time_ms, long max_resume_time_ms)
{
	// Safety
	if (max_resume_time_ms < 0)
	{
		return 0;
	}
	// If a player number is provided, set play list for clients where given player is local only
	if (!at_player_nr.IsNil() && at_player_nr != NO_OWNER)
	{
		C4Player *at_plr = C4Game::Active().Players.Get(at_player_nr);
		if (!at_plr)
		{
			return 0;
		}
		if (!at_plr->LocalControl)
		{
			return 0;
		}
	}
	// Playlist might be a string for the new playlist, a proplist with more info, or nil to reset the playlist
	C4String * playlist = playlist_data.getStr();
	C4PropList *playlist_props = nullptr;
	if (!playlist)
	{
		playlist_props = playlist_data.getPropList();
		if (playlist_props)
		{
			playlist = playlist_props->GetPropertyStr(P_PlayList);
			// Update playlist properties
			C4Value val;
			if (playlist_props->GetProperty(P_MusicBreakMin, &val)) C4Application::Instance().MusicSystem.SetMusicBreakMin(val.getInt());
			if (playlist_props->GetProperty(P_MusicBreakMax, &val)) C4Application::Instance().MusicSystem.SetMusicBreakMax(val.getInt());
			if (playlist_props->GetProperty(P_MusicBreakChance, &val)) C4Application::Instance().MusicSystem.SetMusicBreakChance(val.getInt());
			if (playlist_props->GetProperty(P_MusicMaxPositionMemory, &val)) C4Application::Instance().MusicSystem.SetMusicMaxPositionMemory(val.getInt());
		}
	}
	// Set playlist; count entries
	long files_in_playlist = C4Application::Instance().MusicSystem.SetPlayList(FnStringPar(playlist), force_switch, fade_time_ms, double(max_resume_time_ms)/1000.0f);
	// network/record/replay: return 0 for sync reasons
	if (C4Application::Instance().Control.SyncMode())
	{
		return 0;
	}
	return files_in_playlist;
}

static bool FnGameOver(C4PropList * _this, long iGameOverValue /* provided for future compatibility */)
{
	return !!C4Game::Active().DoGameOver();
}

static bool FnGainScenarioAccess(C4PropList * _this, C4String *szPassword)
{
	if (std::strlen(C4Config::Active().General.MissionAccess.c_str())+std::strlen(FnStringPar(szPassword)) + 3 > CFG_MaxString)
	{
		return false;
	}
	AddModule(C4Config::Active().General.MissionAccess, FnStringPar(szPassword));
	return true;
}

static C4Value FnPlayerMessage(C4PropList * _this, C4Value * parameters)
{
	if (!Object(_this))
	{
		throw NeedObjectContext("PlayerMessage");
	}
	int player_nr = parameters[0].getInt();
	C4String * message = parameters[1].getStr();
	if (!message)
	{
		return C4VBool(false);
	}

	// Speech
	bool is_spoken = false;
	if (std::optional<std::string_view> sound = GetSection(message->GetData(), 1, '$'))
	{
		if (StartSoundEffect(std::string(*sound).c_str(), false, 100, Object(_this)))
		{
			is_spoken = true;
		}
	}

	// Text
	if (!is_spoken)
	{
		std::string buf = FnStringFormat(_this, message, &parameters[2], 8);
		const char * dollar = strchr(buf.c_str(), '$');
		if (dollar)
		{
			buf.resize(dollar - buf.c_str());
		}
		GameMsgObjectPlayer(buf.c_str(), Object(_this), player_nr);
	}
	return C4VBool(true);
}

static C4Value FnMessage(C4PropList * _this, C4Value * Pars)
{
	if (!Object(_this)) throw NeedObjectContext("Message");
	C4String * szMessage = Pars[0].getStr();
	if (!szMessage) return C4VBool(false);

	// Speech
	bool fSpoken=false;
	if (std::optional<std::string_view> sound = GetSection(szMessage->GetData(), 1, '$'))
		if (StartSoundEffect(std::string(*sound).c_str(), false, 100, Object(_this)))
			fSpoken=true;

	// Text
	if (!fSpoken)
	{
		std::string buf = FnStringFormat(_this, szMessage, &Pars[1], 9);
		const char * dollar = strchr(buf.c_str(), '$');
		if (dollar) buf.resize(dollar - buf.c_str());
		GameMsgObject(buf.c_str(), Object(_this));
	}
	return C4VBool(true);
}

// undocumented!
static C4Value FnAddMessage(C4PropList * _this, C4Value * parameters)
{
	if (!Object(_this))
	{
		throw NeedObjectContext("AddMessage");
	}
	C4String * message = parameters[0].getStr();
	if (!message)
	{
		return C4VBool(false);
	}

	C4Game::Active().Messages.Append(C4GM_Target, FnStringFormat(_this, message, &parameters[1], 9).c_str(),
	                  Object(_this), NO_OWNER, 0,0, C4RGB(0xff, 0xff, 0xff));
	return C4VBool(true);
}

static long FnMaterial(C4MaterialMap &materials, C4PropList * _this, C4String *mat_name)
{
	return materials.Get(FnStringPar(mat_name));
}

C4Object* FnPlaceVegetation(C4PropList * _this, C4PropList * Def, long x, long y, long wdt, long hgt, long growth, C4PropList * shape)
{
	if (shape)
	{
		// New-style call with scripted shape
		C4PropList *out_pos = C4PropList::New(nullptr);
		C4Value vout_pos = C4VPropList(out_pos);
		return C4Game::Active().PlaceVegetation(Def, x, y, wdt, hgt, growth, shape, out_pos);
	}
	else
	{
		// Call in old-style shape
		// Local call: relative coordinates
		MakeAbsCoordinates(_this, x, y);
		// Place vegetation
		return C4Game::Active().PlaceVegetation(Def, x, y, wdt, hgt, growth, nullptr, nullptr);
	}
}

C4Object* FnPlaceAnimal(C4PropList * _this, C4PropList * Def)
{
	return C4Game::Active().PlaceAnimal(Def? Def : _this);
}

static bool FnHostile(C4PlayerList &players, C4PropList *, long first, long second, bool one_way)
{
	return one_way ? players.HostilityDeclared(first, second) : players.Hostile(first, second);
}

static bool FnSetHostility(C4PropList * _this, long player_nr1, long player_nr2, bool hostile, bool silent, bool no_calls)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr1);
	if (!player)
	{
		return false;
	}
	// do rejection test first
	if (!no_calls)
	{
		if (!!C4Game::Active().GRBroadcast(PSF_RejectHostilityChange, &C4AulParSet(player_nr1, player_nr2, hostile), true, true))
		{
			return false;
		}
	}
	// OK; set hostility
	bool old_hostility = C4Game::Active().Players.HostilityDeclared(player_nr1, player_nr2);
	if (!player->SetHostility(player_nr2, hostile, silent))
	{
		return false;
	}
	// calls afterwards
	C4Game::Active().GRBroadcast(PSF_OnHostilityChange, &C4AulParSet(C4VInt(player_nr1), C4VInt(player_nr2), C4VBool(hostile), C4VBool(old_hostility)), true);
	return true;
}

static bool FnSetPlrView(C4PropList * _this, long player_nr, C4Object *target, bool immediate_position)
{
	if (!ValidPlr(player_nr))
	{
		return false;
	}
	C4Game::Active().Players.Get(player_nr)->SetViewMode(C4PVM_Target, target, immediate_position);
	return true;
}

static long FnGetPlrViewMode(C4PropList * _this, long player_nr)
{
	if (!ValidPlr(player_nr))
	{
		return -1;
	}
	if (C4Application::Instance().Control.SyncMode())
	{
		return -1;
	}
	return C4Game::Active().Players.Get(player_nr)->ViewMode;
}

static void FnResetCursorView(C4PropList * _this, long player_nr, bool immediate_position)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (player)
	{
		player->ResetCursorView(immediate_position);
	}
}

static C4Object *FnGetPlrView(C4PropList * _this, long player_nr)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player || player->ViewMode != C4PVM_Target)
	{
		return nullptr;
	}
	return player->ViewTarget;
}

// flags for SetPlayerZoom* calls
static const int PLRZOOM_Direct     = 0x01,
                 PLRZOOM_NoIncrease = 0x04,
                 PLRZOOM_NoDecrease = 0x08,
                 PLRZOOM_LimitMin   = 0x10,
                 PLRZOOM_LimitMax   = 0x20,
                 PLRZOOM_Set        = 0x40;

static bool FnSetPlayerZoomByViewRange(C4PropList * _this, long player_nr, long range_wdt, long range_hgt, long flags)
{
	// zoom size safety - both ranges 0 is fine, it causes a zoom reset to default
	if (range_wdt < 0 || range_hgt < 0)
	{
		return false;
	}
	// special player NO_OWNER: apply to all viewports
	if (player_nr == NO_OWNER)
	{
		for (C4Player *player = C4Game::Active().Players.First; player; player = player->Next)
		{
			if (player->Number != NO_OWNER) // can't happen, but would be a crash if it did...
			{
				FnSetPlayerZoomByViewRange(_this, player->Number, range_wdt, range_hgt, flags);
			}
		}
		return true;
	}
	else
	{
		// safety check on player only, so function return result is always in sync
		C4Player *player = C4Game::Active().Players.Get(player_nr);
		if (!player)
		{
			return false;
		}
		// adjust values in player
		if (flags & PLRZOOM_LimitMin) player->SetMinZoomByViewRange(range_wdt, range_hgt, !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		if (flags & PLRZOOM_LimitMax) player->SetMaxZoomByViewRange(range_wdt, range_hgt, !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		// set values after setting min/max to ensure old limits don't block new value
		if ((flags & PLRZOOM_Set) || !(flags & (PLRZOOM_LimitMin | PLRZOOM_LimitMax)))
		{
			player->SetZoomByViewRange(range_wdt, range_hgt, !!(flags & PLRZOOM_Direct), !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		}

	}
	return true;
}

static C4PropList *FnGetPlayerZoomLimits(C4PropList * _this, long player_nr)
{
	// get player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return nullptr;
	}
	// collect limits in a prop list
	// if neither width not height is set for zoom limits, return engine defaults.
	C4PropList *result = C4PropList::New();
	if (!result)
	{
		return nullptr;
	}
	result->SetPropertyByS(C4StringTable::Active().RegString("MaxWidth"), C4VInt((player->ZoomLimitMaxWdt || player->ZoomLimitMaxHgt) ? player->ZoomLimitMaxWdt : C4VP_DefMaxViewRangeX));
	result->SetPropertyByS(C4StringTable::Active().RegString("MaxHeight"), C4VInt(player->ZoomLimitMaxHgt));
	result->SetPropertyByS(C4StringTable::Active().RegString("MaxValue"), C4VInt(fixtoi(player->ZoomLimitMaxVal, 100)));
	result->SetPropertyByS(C4StringTable::Active().RegString("MinWidth"), C4VInt((player->ZoomLimitMinWdt || player->ZoomLimitMinHgt) ? player->ZoomLimitMinWdt : C4VP_DefMinViewRangeX));
	result->SetPropertyByS(C4StringTable::Active().RegString("MinHeight"), C4VInt(player->ZoomLimitMinHgt));
	result->SetPropertyByS(C4StringTable::Active().RegString("MinValue"), C4VInt(fixtoi(player->ZoomLimitMinVal, 100)));
	return result;
}

static bool FnSetPlayerZoom(C4PropList * _this, long player_nr, long zoom, long precision, long flags)
{
	// parameter safety. 0/0 means "reset to default".
	if (zoom < 0 || precision < 0)
	{
		return false;
	}
	// special player NO_OWNER: apply to all viewports
	if (player_nr == NO_OWNER)
	{
		for (C4Player *player = C4Game::Active().Players.First; player; player = player->Next)
		{
			if (player->Number != NO_OWNER) // can't happen, but would be a crash if it did...
			{
				FnSetPlayerZoom(_this, player->Number, zoom, precision, flags);
			}
		}
		return true;
	}
	else
	{
		// zoom factor calculation
		if (!precision)
		{
			precision = 1;
		}
		C4Real fZoom = itofix(zoom, precision);
		// safety check on player only, so function return result is always in sync
		C4Player *player = C4Game::Active().Players.Get(player_nr);
		if (!player)
		{
			return false;
		}
		// adjust values in player
		if (flags & PLRZOOM_LimitMin) player->SetMinZoom(fZoom, !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		if (flags & PLRZOOM_LimitMax) player->SetMaxZoom(fZoom, !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		if ((flags & PLRZOOM_Set) || !(flags & (PLRZOOM_LimitMin | PLRZOOM_LimitMax)))
		{
			player->SetZoom(fZoom, !!(flags & PLRZOOM_Direct), !!(flags & PLRZOOM_NoIncrease), !!(flags & PLRZOOM_NoDecrease));
		}

	}
	return true;
}

static bool FnSetPlayerViewLock(C4PropList * _this, long player_nr, bool is_locked)
{
	// special player NO_OWNER: apply to all players
	if (player_nr == NO_OWNER)
	{
		for (C4Player *player = C4Game::Active().Players.First; player; player=player->Next)
		{
			if (player->Number != NO_OWNER) // can't happen, but would be a crash if it did...
			{
				FnSetPlayerViewLock(_this, player->Number, is_locked);
			}
		}
		return true;
	}
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return false;
	}
	player->SetViewLocked(is_locked);
	return true;
}

static bool FnDoBaseMaterial(C4PropList * _this, long player_nr, C4ID id, long change)
{
	// validity check
	if (!ValidPlr(player_nr))
	{
		return false;
	}
	C4Def *def = C4Id2Def(id);
	if (!def)
	{
		return false;
	}
	// add to material
	long last_count = C4Game::Active().Players.Get(player_nr)->BaseMaterial.GetIDCount(id);
	return C4Game::Active().Players.Get(player_nr)->BaseMaterial.SetIDCount(id, last_count + change, true);
}

static bool FnDoBaseProduction(C4PropList * _this, long player_nr, C4ID id, long change)
{
	// validity check
	if (!ValidPlr(player_nr))
	{
		return false;
	}
	C4Def *def = C4Id2Def(id);
	if (!def)
	{
		return false;
	}
	// add to material
	long last_count = C4Game::Active().Players.Get(player_nr)->BaseProduction.GetIDCount(id);
	return C4Game::Active().Players.Get(player_nr)->BaseProduction.SetIDCount(id, last_count + change, true);
}

static bool FnSetPlrKnowledge(C4PropList * _this, Nillable<long> player_nr, C4ID id, bool remove)
{
	bool success = false;
	// player_nr == nil: Call for all players
	if (player_nr.IsNil())
	{
		for (C4Player *player = C4Game::Active().Players.First; player; player = player->Next)
		{
			if (player->SetKnowledge(id, remove))
			{
				success = true;
			}
		}
	}
	else
	{
		// Otherwise call for requested player
		C4Player *player = C4Game::Active().Players.Get(player_nr);
		if (player)
		{
			success = player->SetKnowledge(id, remove);
		}
	}
	return success;
}

static C4Value FnGetPlrKnowledge(C4PropList * _this, int player_nr, C4ID id, int index, int category)
{
	if (!ValidPlr(player_nr))
	{
		return C4VBool(false);
	}
	// Search by id, check if available, return bool
	if (id)
	{
		return C4VBool(C4Game::Active().Players.Get(player_nr)->Knowledge.GetIDCount(id, 1) != 0);
	}
	// Search indexed item of given category, return C4ID
	return C4VPropList(C4Id2Def(C4Game::Active().Players.Get(player_nr)->Knowledge.GetID( C4Game::Active().Definitions, category, index )));
}

static C4Def * FnGetDefinition(C4PropList * _this, long iIndex)
{
	return C4Game::Active().Definitions.GetDef(iIndex);
}

static C4String * FnGetDefinitionGroupPath(C4PropList * _this)
{
	// Must have loaded all paths
	if (C4Application::Instance().isEditor)
	{
		C4Application::Instance().Console.EnsureDefinitionListInitialized();
	}
	// Resolve definition
	C4Def *def = _this->GetDef();
	if (!def || !def->ConsoleGroupPath)
	{
		return nullptr;
	}
	return C4StringTable::Active().RegString(*def->ConsoleGroupPath);
}

static C4Value FnGetBaseMaterial(C4PropList * _this, int player_nr, C4ID id, int index, int category)
{
	if (!ValidPlr(player_nr))
	{
		return C4VBool(false);
	}
	// Search by id, return available count
	if (id)
	{
		return C4VInt(C4Game::Active().Players.Get(player_nr)->BaseMaterial.GetIDCount(id));
	}
	// Search indexed item of given category, return C4ID
	return C4VPropList(C4Id2Def(C4Game::Active().Players.Get(player_nr)->BaseMaterial.GetID( C4Game::Active().Definitions, category, index )));
}

static C4Value FnGetBaseProduction(C4PropList * _this, int player_nr, C4ID id, int index, int category)
{
	if (!ValidPlr(player_nr))
	{
		return C4VBool(false);
	}
	// Search by id, return available count
	if (id)
	{
		return C4VInt(C4Game::Active().Players.Get(player_nr)->BaseProduction.GetIDCount(id));
	}
	// Search indexed item of given category, return C4ID
	return C4VPropList(C4Id2Def(C4Game::Active().Players.Get(player_nr)->BaseProduction.GetID( C4Game::Active().Definitions, category, index )));
}

static long FnGetWealth(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr)) return 0;
	return players.Get(player_nr)->Wealth;
}

static bool FnSetWealth(C4PlayerList &players, C4PropList * _this, long player_nr, long value)
{
	if (!players.Valid(player_nr)) return false;
	players.Get(player_nr)->SetWealth(value);
	return true;
}

static long FnDoPlayerScore(C4PlayerList &players, C4PropList * _this, long player_nr, long change)
{
	if (!players.Valid(player_nr)) return false;
	return players.Get(player_nr)->DoScore(change);
}

static long FnGetPlayerScore(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr)) return 0;
	return players.Get(player_nr)->CurrentScore;
}

static long FnGetPlayerScoreGain(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr)) return 0;
	return players.Get(player_nr)->CurrentScore - players.Get(player_nr)->InitialScore;
}

static C4Object *FnGetHiRank(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr)) return nullptr;
	return players.Get(player_nr)->GetHiRankActiveCrew();
}

static C4Object *FnGetCrew(C4PlayerList &players, C4PropList * _this, long player_nr, long index)
{
	if (!players.Valid(player_nr)) return nullptr;
	return players.Get(player_nr)->Crew.GetObject(index);
}

static long FnGetCrewCount(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	if (!players.Valid(player_nr)) return 0;
	return players.Get(player_nr)->Crew.ObjectCount();
}

static long FnGetPlayerCount(C4PlayerList &players, C4PropList * _this, long type)
{
	if (!type)
	{
		return players.GetCount();
	}
	else
	{
		return players.GetCount((C4PlayerType) type);
	}
}

static long FnGetPlayerByIndex(C4PlayerList &players, C4PropList * _this, long index, long type)
{
	C4Player *player;
	if (type)
	{
		player = players.GetByIndex(index, (C4PlayerType) type);
	}
	else
	{
		player = players.GetByIndex(index);
	}
	if (!player) return NO_OWNER;
	return player->Number;
}

static long FnEliminatePlayer(C4PropList * _this, long player_nr, bool remove_direct)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return false;
	}
	// direct removal?
	if (remove_direct)
	{
		// do direct removal (no fate)
		if (C4Application::Instance().Control.isCtrlHost())
		{
			C4Game::Active().Input.Add(CID_RemovePlr, std::make_unique<C4ControlRemovePlr>(player_nr, false));
		}
		return true;
		}
	else
	{
		// do regular elimination
		if (player->Eliminated)
		{
			return false;
		}
		player->Eliminate();
	}
	return true;
}

// undocumented!
static bool FnSurrenderPlayer(C4PropList * _this, long player_nr)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return false;
	}
	if (player->Eliminated)
	{
		return false;
	}
	player->Surrender();
	return true;
}

// undocumented!
static bool FnSetLeaguePerformance(C4PropList * _this, long iScore, long player_id)
{
	if (!C4Game::Active().Parameters.isLeague())
	{
		return false;
	}
	if (player_id && !C4Game::Active().PlayerInfos.GetPlayerInfoByID(player_id))
	{
		return false;
	}
	C4Game::Active().RoundResults.SetLeaguePerformance(iScore, player_id);
	return true;
}


static const int32_t CSPF_FixedAttributes = 1 << 0,
                     CSPF_NoScenarioInit = 1 << 1,
                     CSPF_NoEliminationCheck = 1 << 2,
                     CSPF_Invisible = 1 << 3,
                     CSPF_NoScenarioSave = 1 << 4;


static bool FnCreateScriptPlayer(C4PropList * _this, C4String *name, long dwColor, long team_id, long dwFlags, C4ID idExtra)
{
	// safety
	if (!name || name->GetData().empty())
	{
		return false;
	}
	// this script command puts a new script player info into the list
	// the actual join will be delayed and synchronized via queue
	// processed by control host only - clients/replay/etc. will perform the join via queue
	if (!C4Application::Instance().Control.isCtrlHost())
	{
		return true;
	}
	auto pScriptPlrInfo = std::make_unique<C4PlayerInfo>();
	uint32_t dwInfoFlags = 0u;
	if (dwFlags & CSPF_FixedAttributes   ) dwInfoFlags |= C4PlayerInfo::PIF_AttributesFixed;
	if (dwFlags & CSPF_NoScenarioInit    ) dwInfoFlags |= C4PlayerInfo::PIF_NoScenarioInit;
	if (dwFlags & CSPF_NoEliminationCheck) dwInfoFlags |= C4PlayerInfo::PIF_NoEliminationCheck;
	if (dwFlags & CSPF_Invisible         ) dwInfoFlags |= C4PlayerInfo::PIF_Invisible;
	if (dwFlags & CSPF_NoScenarioSave)     dwInfoFlags |= C4PlayerInfo::PIF_NoScenarioSave;
	pScriptPlrInfo->SetAsScriptPlayer(name->GetCStr(), dwColor, dwInfoFlags, idExtra);
	pScriptPlrInfo->SetTeam(team_id);
	C4ClientPlayerInfos JoinPkt(nullptr, true, std::move(pScriptPlrInfo));
	// add to queue!
	C4Game::Active().PlayerInfos.DoPlayerInfoUpdate(&JoinPkt);
	// always successful for sync reasons
	return true;
}

static C4Object *FnGetCursor(C4PropList * _this, long player_nr)
{
	// get player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	// invalid player?
	if (!player)
	{
		return nullptr;
	}
	return player->Cursor;
}

// undocumented!
static C4Object *FnGetViewCursor(C4PropList * _this, long player_nr)
{
	// get player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	// get viewcursor
	return player ? player->ViewCursor : nullptr;
}

static bool FnSetCursor(C4PropList * _this, long player_nr, C4Object *obj, bool no_select_arrow)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player || (obj && !obj->Status) || (obj && obj->CrewDisabled)) return false;
	player->SetCursor(obj, !no_select_arrow);
	return true;
}

// undocumented!
static bool FnSetViewCursor(C4PropList * _this, long player_nr, C4Object *obj)
{
	// get player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	// invalid player?
	if (!player)
	{
		return false;
	}
	// set viewcursor
	player->ViewCursor = obj;
	return true;
}

static long FnGetWind(C4Simulation &sim, C4PropList * _this, long x, long y, bool global)
{
	// global wind
	if (global)
	{
		return sim.Weather.Wind;
	}
	// local wind
	MakeAbsCoordinates(_this, x, y);
	return sim.Weather.GetWind(sim.Landscape, x, y);
}

static void FnSetAmbientBrightness(C4PropList * _this, long brightness)
{
	if (C4Game::Active().Landscape.HasFoW())
	{
		C4Game::Active().Landscape.GetFoW()->Ambient.SetBrightness(brightness / 100.);
	}
}

static long FnGetAmbientBrightness(C4PropList * _this)
{
	if (!C4Game::Active().Landscape.HasFoW())
	{
		return 100;
	}
	return static_cast<long>(C4Game::Active().Landscape.GetFoW()->Ambient.GetBrightness() * 100. + 0.5);
}

static bool FnLandscapeWrapX(C4Landscape &landscape, C4PropList *)
{
	return landscape.XAxis.period != 0;
}

static long FnNormalizeX(C4Landscape &landscape, C4PropList *, int32_t pos)
{
	return landscape.XAxis.Normalize(pos);
}

static long FnWorldDeltaX(C4Landscape &landscape, C4PropList *, int32_t from, int32_t to)
{
	return landscape.XAxis.Delta(from, to);
}

static bool FnLandscapeWrapY(C4Landscape &landscape, C4PropList *)
{
	return landscape.YAxis.period != 0;
}

static long FnNormalizeY(C4Landscape &landscape, C4PropList *, int32_t pos)
{
	return landscape.YAxis.Normalize(pos);
}

static long FnWorldDeltaY(C4Landscape &landscape, C4PropList *, int32_t from, int32_t to)
{
	return landscape.YAxis.Delta(from, to);
}

static long FnWorldDistance(C4Landscape &landscape, C4PropList *, int32_t x, int32_t y, int32_t x2, int32_t y2)
{
	return landscape.WorldDistance(x, y, x2, y2);
}

static long FnWorldAngle(C4Landscape &landscape, C4PropList *, int32_t x, int32_t y, int32_t x2, int32_t y2, int32_t prec)
{
	return Angle(0, 0, landscape.XAxis.Delta(x, x2), landscape.YAxis.Delta(y, y2), prec ? prec : 1);
}

static long FnLandscapeWidth(C4Landscape &landscape, C4PropList * _this)
{
	return landscape.GetWidth();
}

static long FnLandscapeHeight(C4Landscape &landscape, C4PropList * _this)
{
	return landscape.GetHeight();
}

static void FnShakeFree(C4PropList * _this, long x, long y, long radius)
{
	C4Game::Active().Landscape.ShakeFree(x, y,radius);
}

static long FnDigFree(C4PropList * _this, long x, long y, long radius, bool no_dig2objects, bool no_instability_check)
{
	return C4Game::Active().Landscape.DigFree(x, y,radius, Object(_this), no_dig2objects, no_instability_check);
}

static long FnDigFreeRect(C4PropList * _this, long x, long y, long wdt, long hgt, bool no_dig2objects, bool no_instability_check)
{
	return C4Game::Active().Landscape.DigFreeRect(x, y, wdt, hgt, Object(_this), no_dig2objects, no_instability_check);
}

static void FnClearFreeRect(C4PropList * _this, long x, long y, long wdt, long hgt)
{
	C4Game::Active().Landscape.ClearFreeRect(x, y, wdt, hgt);
}

static bool FnPathFree(C4Landscape &land, C4PropList * _this, long x1, long y1, long x2, long y2)
{
	return PathFree(land, x1, y1, x2, y2);
}

// undocumented!
static C4ValueArray* FnPathFree2(C4Landscape &land, C4PropList * _this, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
	int32_t x = -1, y = -1;
	if (!PathFree(land, x1, y1, x2, y2, &x, &y))
	{
		C4ValueArray *array = new C4ValueArray(2);
		array->SetItem(0, C4VInt(x));
		array->SetItem(1, C4VInt(y));
		return array;
	}
	return nullptr;
}

static C4Object* FnObject(C4GameObjects &objects, C4PropList * _this, long iNumber)
{
	return objects.SafeObjectPointer(iNumber);
	// See FnObjectNumber
}

static C4Value FnGameCallEx(C4PropList * _this, C4Value * parameters)
{
	C4String * fn = parameters[0].getStr();
	if (!fn) return C4Value();

	// copy parameters
	C4AulParSet ParSet;
	ParSet.Copy(&parameters[1], 9);
	// Call
	return C4Game::Active().GRBroadcast(fn->GetCStr(), &ParSet, true);
}

static C4Object * FnEditCursor(C4PropList * _this)
{
	if (C4Application::Instance().Control.SyncMode())
	{
		return nullptr;
	}
	return C4Application::Instance().Console.EditCursor.GetTarget();
}

static bool FnIsNetwork(C4PropList * _this) { return C4Game::Active().Parameters.IsNetworkGame; }

static bool FnIsEditor(C4PropList * _this) { return C4Game::Active().Parameters.IsEditor; }

// undocumented!
static C4String *FnGetLeague(C4PropList * _this, long idx)
{
	// get indexed league
	std::optional<std::string_view> league = GetSection(C4Game::Active().Parameters.League, idx);
	// empty sections give nil, too
	if (!league || league->empty()) return nullptr;
	return String(std::string(*league).c_str());
}

static int32_t FnGetLeagueScore(C4PropList * _this, long player_id)
{
	// security
	if (player_id < 1)
	{
		return 0;
	}
	// get info
	C4PlayerInfo *info = C4Game::Active().PlayerInfos.GetPlayerInfoByID(player_id);
	if (!info)
	{
		return 0;
	}
	// get league score
	return info->getLeagueScore();
}

static bool FnSetLeagueProgressData(C4PropList * _this, C4String *pNewData, long player_id)
{
	if (C4Game::Active().Parameters.League.empty() || !player_id)
	{
		return false;
	}
	C4PlayerInfo *info = C4Game::Active().PlayerInfos.GetPlayerInfoByID(player_id);
	if (!info)
	{
		return false;
	}
	info->SetLeagueProgressData(pNewData ? pNewData->GetCStr() : nullptr);
	return true;
}

static C4String *FnGetLeagueProgressData(C4PropList * _this, long player_id)
{
	if (C4Game::Active().Parameters.League.empty())
	{
		return nullptr;
	}
	C4PlayerInfo *info = C4Game::Active().PlayerInfos.GetPlayerInfoByID(player_id);
	if (!info)
	{
		return nullptr;
	}
	return String(info->GetLeagueProgressData());
}

// undocumented!
static bool FnTestMessageBoard(C4PropList * _this, long player_nr, bool test_if_in_use)
{
	// multi-query-MessageBoard is always available if the player is valid =)
	// (but it won't do anything in developer mode...)
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player) return false;
	if (!test_if_in_use) return true;
	// single query only if no query is scheduled
	return player->HasMessageBoardQuery();
}

// undocumented!
static bool FnCallMessageBoard(C4PropList * _this, C4Object *obj, bool upper_case, C4String *query_string, long player_nr)
{
	if (!obj)
	{
		obj = Object(_this);
	}
	if (obj && !obj->Status)
	{
		return false;
	}
	// check player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return false;
	}
	// remove any previous
	player->CallMessageBoard(obj, FnStringPar(query_string), !!upper_case);
	return true;
}

// undocumented!
static bool FnAbortMessageBoard(C4PropList * _this, C4Object *obj, long player_nr)
{
	if (!obj)
	{
		obj = Object(_this);
	}
	// check player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player)
	{
		return false;
	}
	// close TypeIn if active
	C4Game::Active().MessageInput.AbortMsgBoardQuery(obj, player_nr);
	// abort for it
	return player->RemoveMessageBoardQuery(obj);
}

static void FnSetFoW(C4PropList * _this, bool enabled, long player_nr)
{
	// safety
	if (!ValidPlr(player_nr))
	{
		return;
	}
	// set enabled
	C4Game::Active().Players.Get(player_nr)->SetFoW(!!enabled);
}

static long FnSetMaxPlayer(C4PropList * _this, long player_count)
{
	// think positive! :)
	if (player_count < 0)
	{
		return false;
	}
	// script functions don't need to pass ControlQueue!
	C4Game::Active().Parameters.MaxPlayers = player_count;
	// success
	return true;
}

static bool FnGetScenarioAccess(C4PropList * _this, C4String *password)
{
	// safety
	if (!password) return false;

	// non-sync mode: warn
	if (C4Application::Instance().Control.SyncMode())
	{
		Log("Warning: using GetScenarioAccess may cause desyncs when playing records!");
	}

	return IsModule(C4Config::Active().General.MissionAccess, FnStringPar(password));
}

// Helper to read or write a value from/to a structure. Must be two
class C4ValueCompiler : public StdCompiler
{
public:
	C4ValueCompiler(const char **pszNames, int iNameCnt, int iEntryNr)
			: pszNames(pszNames), iNameCnt(iNameCnt), iEntryNr(iEntryNr)
	{  }

	bool isDeserializer() override { return false; }
	bool hasNaming() override { return true; }
	bool isVerbose() override { return false; }

	bool Name(const char *szName) override
	{
		// match possible? (no match yet / continued match)
		if (!iMatchStart || haveCurrentMatch())
			// already got all names?
			if (!haveCompleteMatch())
				// check name
				if (SEqual(pszNames[iMatchCount], szName))
				{
					// got match
					if (!iMatchCount) iMatchStart = iDepth + 1;
					iMatchCount++;
				}
		iDepth++;
		return true;
	}

	bool Default(const char *szName) override
	{
		// Always process values even if they are default!
		return false;
	}

	void NameEnd(bool fBreak = false) override
	{
		// end of matched name section?
		if (haveCurrentMatch())
		{
			iMatchCount--;
			if (!iMatchCount) iMatchStart = 0;
		}
		iDepth--;
	}

	void Begin() override
	{
		// set up
		iDepth = iMatchStart = iMatchCount = 0;
	}

protected:
	// value function forward to be overwritten by get or set compiler
	virtual void ProcessInt(int32_t &rInt) = 0;
	virtual void ProcessBool(bool &rBool) = 0;
	virtual void ProcessChar(char &rChar) = 0;
	virtual void ProcessString(std::string &str, bool isID) = 0;

	// value functions
private:
	template<class T>
	void MaybeProcessInt(T &t)
	{
		if (haveCompleteMatch() && !iEntryNr--)
		{
			int32_t i = t;
			ProcessInt(i);
			t = i; 
		}
	}
public:
	void DWord(int32_t &rInt) override { MaybeProcessInt(rInt); }
	void DWord(uint32_t &rInt) override { MaybeProcessInt(rInt); }
	void Word(int16_t &rShort) override { MaybeProcessInt(rShort); }
	void Word(uint16_t &rShort) override { MaybeProcessInt(rShort); }
	void Byte(int8_t &rByte) override { MaybeProcessInt(rByte); }
	void Byte(uint8_t &rByte) override { MaybeProcessInt(rByte); }
	void Boolean(bool &rBool) override { if (haveCompleteMatch()) if (!iEntryNr--) ProcessBool(rBool); }
	void Character(char &rChar) override { if (haveCompleteMatch()) if (!iEntryNr--) ProcessChar(rChar); }

	// The C4ID-Adaptor will set RCT_ID for it's strings (see C4Id.h), so we don't have to guess the type.
	void String(std::string &str, RawCompileType type) override
	{ if (haveCompleteMatch()) if (!iEntryNr--) ProcessString(str, type == StdCompiler::RCT_ID); }
	void Raw(void *pData, size_t iSize, RawCompileType eType = RCT_Escaped) override
	{ /* C4Script can't handle this */ }

private:

	// Name(s) of the entry to read
	const char **pszNames;
	int iNameCnt;
	// Number of the element that is to be read
	int iEntryNr;

	// current depth
	int iDepth;
	// match start (where did the first name match?),
	// match count (how many names did match, from that point?)
	int iMatchStart, iMatchCount;

private:
	// match active?
	bool haveCurrentMatch() const { return iDepth + 1 == iMatchStart + iMatchCount; }
	// match complete?
	bool haveCompleteMatch() const { return haveCurrentMatch() && iMatchCount == iNameCnt; }
};

class C4ValueGetCompiler : public C4ValueCompiler
{
private:
	// Result
	C4Value Res;
public:
	C4ValueGetCompiler(const char **pszNames, int iNameCnt, int iEntryNr)
			: C4ValueCompiler(pszNames, iNameCnt, iEntryNr)
	{  }

	// Result-getter
	const C4Value &getResult() const { return Res; }

protected:
	// get values as C4Value
	void ProcessInt(int32_t &rInt) override { Res = C4VInt(rInt); }
	void ProcessBool(bool &rBool) override { Res = C4VBool(rBool); }
	void ProcessChar(char &rChar) override { Res = C4VString(FormatString("%c", rChar)); }

	void ProcessString(std::string &str, bool fIsID) override
	{ Res = (fIsID ? C4VPropList(C4Id2Def(C4ID(str.c_str()))) : C4VString(str.c_str())); }
};

// Use the compiler to find a named value in a structure
template <class T>
C4Value GetValByStdCompiler(const char *strEntry, const char *strSection, int iEntryNr, const T &rFrom)
{
	// Set up name array, create compiler
	const char *szNames[2] = { strSection ? strSection : strEntry, strSection ? strEntry : nullptr };
	C4ValueGetCompiler Comp(szNames, strSection ? 2 : 1, iEntryNr);

	// Compile
	try
	{
		Comp.Decompile(rFrom);
		return Comp.getResult();
	}
	// Should not happen, catch it anyway.
	catch (const StdCompiler::Exception &)
	{
		return C4VNull;
	}
}

static C4Value FnGetDefCoreVal(C4PropList * _this, C4String * strEntry, C4String * strSection, int iEntryNr)
{
	if (!_this || !_this->GetDef())
		throw NeedNonGlobalContext("GetDefCoreVal");

	return GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, mkNamingAdapt(*_this->GetDef(), "DefCore"));
}

static C4Value FnGetObjectVal(C4Object * _this, C4String * strEntry, C4String * strSection, int iEntryNr)
{
	// get value
	C4ValueNumbers numbers;
	C4Value retval = GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, mkNamingAdapt(mkParAdapt(*Object(_this), &numbers), "Object"));
	numbers.Denumerate();
	retval.Denumerate(&numbers);
	return retval;
}

static C4Value FnGetObjectInfoCoreVal(C4Object * _this, C4String * strEntry, C4String * strSection, int iEntryNr)
{
	// get obj info
	C4ObjectInfo* pObjInfo = Object(_this)->Info;

	if (!pObjInfo) return C4VNull;

	// get obj info core
	C4ObjectInfoCore* pObjInfoCore = (C4ObjectInfoCore*) pObjInfo;

	// get value
	return GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, mkNamingAdapt(*pObjInfoCore, "ObjectInfo"));
}

static C4Value FnGetScenarioVal(C4PropList * _this, C4String * strEntry, C4String * strSection, int iEntryNr)
{
	return GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, mkParAdapt(C4Game::Active().C4S, false));
}

static C4Value FnGetPlayerVal(C4PropList * _this, C4String * strEntry, C4String * strSection, int player_nr, int iEntryNr)
{
	// get player
	C4Player* pPlayer = C4Game::Active().Players.Get(player_nr);
	if (!pPlayer) return C4Value();

	// get value
	C4ValueNumbers numbers;
	C4Value retval = GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, mkNamingAdapt(mkParAdapt(*pPlayer, &numbers), "Player"));
	numbers.Denumerate();
	retval.Denumerate(&numbers);
	return retval;
}

static C4Value FnGetPlayerInfoCoreVal(C4PropList * _this, C4String * strEntry, C4String * strSection, int player_nr, int iEntryNr)
{
	// get player
	C4Player* pPlayer = C4Game::Active().Players.Get(player_nr);
	if (!pPlayer) return C4Value();

	// get plr info core
	C4PlayerInfoCore* pPlayerInfoCore = (C4PlayerInfoCore*) pPlayer;

	// get value
	return GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr,
			iEntryNr, *pPlayerInfoCore);
}

static C4Value FnGetMaterialVal(C4MaterialMap &materials, C4PropList * _this, C4String * strEntry,  C4String* strSection, int iMat, int iEntryNr)
{
	if (iMat < 0 || iMat >= materials.Num) return C4Value();

	// get material
	C4Material *pMaterial = &materials.Map[iMat];

	// get plr info core
	C4MaterialCore* pMaterialCore = static_cast<C4MaterialCore*>(pMaterial);

	// get value
	return GetValByStdCompiler(FnStringPar(strEntry), strSection ? strSection->GetCStr() : nullptr, iEntryNr, *pMaterialCore);
}

static C4String *FnMaterialName(C4MaterialMap &materials, C4PropList * _this, long iMat)
{
	// mat valid?
	if (iMat < 0 || iMat >= materials.Num) return nullptr;
	// return mat name
	return String(materials.Map[iMat].Name.c_str());
}

static bool FnSetSky(C4PropList * _this, C4String * name)
{
	if (!name) return false;
	auto& sky = C4Game::Active().Landscape.GetSky();

	// Open Graphics.ocg -- we might need to fetch some shader (slices)
	// from there when reloading the sky.
	if (!C4Application::Instance().GraphicsResource.RegisterGlobalGraphics()) return false;
	if (!C4Application::Instance().GraphicsResource.RegisterMainGroups()) return false;

	sky.Clear();
	const bool result = sky.Init(false, name->GetCStr());

	// close Graphics.ocg again
	C4Application::Instance().GraphicsResource.CloseFiles();

	return result;
}

static bool FnSetSkyAdjust(C4PropList * _this, long dwAdjust, long dwBackClr)
{
	// set adjust
	C4Game::Active().Landscape.GetSky().SetModulation(dwAdjust, dwBackClr);
	// success
	return true;
}

static bool FnSetMatAdjust(C4PropList * _this, long dwAdjust)
{
	// set adjust
	C4Game::Active().Landscape.SetModulation(dwAdjust);
	// success
	return true;
}

static long FnGetSkyAdjust(C4PropList * _this, bool fBackColor)
{
	// get adjust
	return C4Game::Active().Landscape.GetSky().GetModulation(!!fBackColor);
}

static long FnGetMatAdjust(C4PropList * _this)
{
	// get adjust
	return C4Game::Active().Landscape.GetModulation();
}

static long FnGetTime(C4PropList * _this)
{
	// check network, record, etc
	if (C4Application::Instance().Control.SyncMode()) return 0;
	return C4TimeMilliseconds::Now().AsInt();
}

static C4Value FnSetPlrExtraData(C4PropList * _this, int player_nr, C4String * DataName, const C4Value & Data)
{
	const char * strDataName = FnStringPar(DataName);
	// do not allow data type C4V_Array or C4V_C4Object
	if (Data.GetType() != C4V_Nil &&
	    Data.GetType() != C4V_Int &&
	    Data.GetType() != C4V_Bool &&
	    Data.GetType() != C4V_String) return C4VNull;
	C4Player* pPlayer = C4Game::Active().Players.Get(player_nr);
	if (!pPlayer) return C4Value();
	// no name list created yet?
	if (!pPlayer->ExtraData.pNames)
		// create name list
		pPlayer->ExtraData.CreateTempNameList();
	// data name already exists?
	long ival;
	if ((ival = pPlayer->ExtraData.pNames->GetItemNr(strDataName)) != -1)
		pPlayer->ExtraData[ival] = Data;
	else
	{
		// add name
		pPlayer->ExtraData.pNames->AddName(strDataName);
		// get val id & set
		if ((ival = pPlayer->ExtraData.pNames->GetItemNr(strDataName)) == -1) return C4Value();
		pPlayer->ExtraData[ival] = Data;
	}
	// ok, return the value that has been set
	return Data;
}

static C4Value FnGetPlrExtraData(C4PropList * _this, int player_nr, C4String * DataName)
{
	const char *strDataName = FnStringPar(DataName);
	C4Player* pPlayer = C4Game::Active().Players.Get(player_nr);
	if (!pPlayer) return C4Value();
	// no name list?
	if (!pPlayer->ExtraData.pNames) return C4Value();
	long ival;
	if ((ival = pPlayer->ExtraData.pNames->GetItemNr(strDataName)) == -1) return C4Value();
	// return data
	return pPlayer->ExtraData[ival];
}

// undocumented!
static long FnDrawMatChunks(C4PropList * _this, long tx, long ty, long twdt, long thgt, long icntx, long icnty, C4String *strMaterial, C4String *strTexture, bool bIFT)
{
	return C4Game::Active().Landscape.DrawChunks(tx, ty, twdt, thgt, icntx, icnty, FnStringPar(strMaterial), FnStringPar(strTexture), bIFT != 0);
}

static long FnDrawMap(C4PropList * _this, long iX, long iY, long iWdt, long iHgt, C4String *szMapDef)
{
	// draw it!
	// don't clear the old map before drawing
	return C4Game::Active().Landscape.DrawMap(iX, iY, iWdt, iHgt, FnStringPar(szMapDef), true);
}

static long FnDrawDefMap(C4PropList * _this, long iX, long iY, long iWdt, long iHgt, C4String *szMapDef)
{
	// draw it!
	// don't clear the old map before drawing
	return C4Game::Active().Landscape.DrawDefMap(iX, iY, iWdt, iHgt, FnStringPar(szMapDef), true);
}

static bool FnCreateParticle(C4PropList * _this, C4String *name, C4Value x, C4Value y, C4Value speedX, C4Value speedY, C4Value lifetime, C4PropList *properties, int amount)
{
	// safety
	C4Object *obj = Object(_this);
	if (obj && !_this->Status) return false;
#ifndef USE_CONSOLE
	if (amount <= 0) amount = 1;
	
	// get particle
	C4ParticleDef *pDef = C4Game::Active().Particles.definitions.GetDef(FnStringPar(name));
	if (!pDef) return false;
	// construct data
	C4ParticleValueProvider valueX, valueY, valueSpeedX, valueSpeedY, valueLifetime;
	valueX.Set(x);
	valueY.Set(y);
	valueSpeedX.Set(speedX);
	valueSpeedY.Set(speedY);
	valueLifetime.Set(lifetime);
	// create
	C4Game::Active().Particles.Create(pDef, valueX, valueY, valueSpeedX, valueSpeedY, valueLifetime, properties, amount, obj);
#endif
	// success, even if not created
	return true;
}

static bool FnClearParticles(C4PropList * _this)
{
#ifndef USE_CONSOLE
	C4Object *obj;
	if ((obj = Object(_this)))
	{
		if (obj->BackParticles)
			obj->BackParticles->Clear();
		if (obj->FrontParticles)
			obj->FrontParticles->Clear();
	}
	else
	{
		if (C4Game::Active().Particles.GetGlobalParticles())
			C4Game::Active().Particles.GetGlobalParticles()->Clear();
	}
#endif
	// always return true
	return true;
}

static C4ValueArray* FnPV_Linear(C4PropList * _this, C4Value startValue, C4Value endValue)
{
	C4ValueArray *array = new C4ValueArray(3);
	array->SetItem(0, C4VInt(C4PV_Linear));
	array->SetItem(1, startValue);
	array->SetItem(2, endValue);
	return array;
}

static C4ValueArray* FnPV_Random(C4PropList * _this, C4Value startValue, C4Value endValue, C4Value rerollInterval, C4Value seed)
{
	C4ValueArray *array = new C4ValueArray(4);
	array->SetItem(0, C4VInt(C4PV_Random));
	array->SetItem(1, startValue);
	array->SetItem(2, endValue);
	array->SetItem(3, rerollInterval);
	array->SetItem(4, seed);
	return array;
}

static C4ValueArray* FnPV_Direction(C4PropList * _this, C4Value factor)
{
	C4ValueArray *array = new C4ValueArray(2);
	array->SetItem(0, C4VInt(C4PV_Direction));
	array->SetItem(1, factor.GetType() != C4V_Nil ? factor : C4VInt(1000));
	return array;
}

static C4ValueArray* FnPV_Step(C4PropList * _this, C4Value step, C4Value startValue, C4Value delay, C4Value maximumValue)
{
	C4ValueArray *array = new C4ValueArray(5);
	array->SetItem(0, C4VInt(C4PV_Step));
	array->SetItem(1, step);
	array->SetItem(2, startValue);
	array->SetItem(3, delay);
	array->SetItem(4, maximumValue);
	return array;
}

static C4Value FnPV_KeyFrames(C4PropList * _this, C4Value *pars)
{
	C4ValueArray *array = new C4ValueArray(C4AUL_MAX_Par);
	array->SetItem(0, C4VInt(C4PV_KeyFrames));
	const int offset = 1;

	// Read all parameters
	int i = 0;
	for (; i < C4AUL_MAX_Par; i++)
	{
		C4Value Data = *(pars++);
		// No data given?
		if (Data.GetType() == C4V_Nil) break;

		array->SetItem(offset + i, Data);
	}
	array->SetSize(i + offset);
	return C4Value(array);
}

static C4ValueArray* FnPV_Sin(C4PropList * _this, C4Value value, C4Value amplitude, C4Value offset)
{
	C4ValueArray *array = new C4ValueArray(5);
	array->SetItem(0, C4VInt(C4PV_Sin));
	array->SetItem(1, value);
	array->SetItem(2, amplitude);
	array->SetItem(3, offset);
	return array;
}

static C4ValueArray* FnPV_Cos(C4PropList * _this, C4Value value, C4Value amplitude, C4Value offset)
{
	C4ValueArray *array = new C4ValueArray(5);
	array->SetItem(0, C4VInt(C4PV_Cos));
	array->SetItem(1, value);
	array->SetItem(2, amplitude);
	array->SetItem(3, offset);
	return array;
}

static C4ValueArray* FnPV_Speed(C4PropList * _this, C4Value factor, C4Value startValue)
{
	C4ValueArray *array = new C4ValueArray(3);
	array->SetItem(0, C4VInt(C4PV_Speed));
	array->SetItem(1, factor.GetType() == C4V_Nil ? C4VInt(1000) : factor);
	array->SetItem(2, startValue);
	return array;
}

static C4ValueArray* FnPV_Wind(C4PropList * _this, C4Value factor, C4Value startValue)
{
	C4ValueArray *array = new C4ValueArray(3);
	array->SetItem(0, C4VInt(C4PV_Wind));
	array->SetItem(1, factor.GetType() == C4V_Nil ? C4VInt(1000) : factor);
	array->SetItem(2, startValue);
	return array;
}

static C4ValueArray* FnPV_Gravity(C4PropList * _this, C4Value factor, C4Value startValue)
{
	C4ValueArray *array = new C4ValueArray(3);
	array->SetItem(0, C4VInt(C4PV_Gravity));
	array->SetItem(1, factor.GetType() == C4V_Nil ? C4VInt(1000) : factor);
	array->SetItem(2, startValue);
	return array;
}

static C4ValueArray* FnPC_Die(C4PropList * _this)
{
	C4ValueArray *array = new C4ValueArray(1);
	array->SetItem(0, C4VInt(C4PC_Die));
	return array;
}

static C4ValueArray* FnPC_Bounce(C4PropList * _this, C4Value bouncyness)
{
	C4ValueArray *array = new C4ValueArray(2);
	array->SetItem(0, C4VInt(C4PC_Bounce));
	array->SetItem(1, bouncyness.GetType() != C4V_Nil ? bouncyness : C4VInt(1000));
	return array;
}

static C4ValueArray* FnPC_Stop(C4PropList * _this)
{
	C4ValueArray *array = new C4ValueArray(1);
	array->SetItem(0, C4VInt(C4PC_Stop));
	return array;
}

static bool FnSetSkyParallax(C4PropList * _this, Nillable<long> iMode, Nillable<long> iParX, Nillable<long> iParY, Nillable<long> iXDir, Nillable<long> iYDir, Nillable<long> iX, Nillable<long> iY)
{
	// set all parameters that aren't nil
	if (!iMode.IsNil())
		if (Inside<long>(iMode, 0, 1)) C4Game::Active().Landscape.GetSky().ParallaxMode = iMode;
	if (!iParX.IsNil() && iParX) C4Game::Active().Landscape.GetSky().ParX = iParX;
	if (!iParY.IsNil() && iParY) C4Game::Active().Landscape.GetSky().ParY = iParY;
	if (!iXDir.IsNil()) C4Game::Active().Landscape.GetSky().xdir = itofix(iXDir);
	if (!iYDir.IsNil()) C4Game::Active().Landscape.GetSky().ydir = itofix(iYDir);
	if (!iX.IsNil()) C4Game::Active().Landscape.GetSky().x = itofix(iX);
	if (!iY.IsNil()) C4Game::Active().Landscape.GetSky().y = itofix(iY);
	// success
	return true;
}

// Keep the legacy flags argument for scripts. Reload always replaces the full definition.
static long FnReloadDef(C4PropList *_this, C4ID id, long)
{
	auto &game = C4Game::Active();
	auto *obj = Object(_this);
	auto *def = id ? game.Definitions.ID2Def(id) : obj ? obj->Def : nullptr;
	return def && game.ReloadDef(def->id);
}

static long FnReloadParticle(C4PropList * _this, C4String *szParticleName)
{
	// perform reload
	return C4Game::Active().ReloadParticle(FnStringPar(szParticleName));
}

static bool FnSetGamma(C4PropList * _this, long iRed, long iGreen, long iBlue, long iRampIndex)
{
	C4Application::Instance().pDraw->SetGamma(float(iRed) / 100,
	                float(iGreen) / 100,
	                float(iBlue) / 100,
	                iRampIndex);
	return true;
}

static bool FnResetGamma(C4PropList * _this, long iRampIndex)
{
	C4Game::Active().SetDefaultGamma();
	return true;
}

static Nillable<long> FnAddFragmentShader(C4PropList * _this, C4String * name, C4String * shader)
{
	if (!name || !shader) return C4Void();
	return C4Application::Instance().GraphicsSystem.ScriptShader.Add(name->GetCStr(), C4ScriptShader::FragmentShader, shader->GetCStr());
}

static bool FnRemoveShader(C4PropList * _this, long id)
{
	return C4Application::Instance().GraphicsSystem.ScriptShader.Remove(id);
}

// undocumented!

static Nillable<long> FnGetPathLength(C4Simulation &sim, C4PropList *, long x, long y, long toX, long toY, long level)
{
	long length = 0;
	auto waypoint = [&](int32_t nextX, int32_t nextY, C4Object *)
	{
		length += sim.Landscape.WorldDistance(x, y, nextX, nextY);
		x = nextX;
		y = nextY;
		return true;
	};
	auto &finder = sim.Objects.PathFinder;
	finder.SetLevel(level ? level : 1);
	if (!finder.Find(x, y, toX, toY, waypoint)) return C4Void();
	return length + sim.Landscape.WorldDistance(x, y, toX, toY);
}

// undocumented!
static long FnSetTextureIndex(C4PropList * _this, C4String *psMatTex, long iNewIndex, bool fInsert)
{
	if (!Inside(iNewIndex, 0l, 255l)) return false;
	return C4Game::Active().Landscape.SetTextureIndex(FnStringPar(psMatTex), uint8_t(iNewIndex), !!fInsert);
}

// undocumented!
static long FnRemoveUnusedTexMapEntries(C4PropList * _this)
{
	C4Game::Active().Landscape.RemoveUnusedTexMapEntries();
	return true;
}

static const int32_t DMQ_Sky = 0, // draw w/ sky IFT
                     DMQ_Sub = 1, // draw w/ tunnel IFT
                     DMQ_Bridge = 2; // draw only over materials you can bridge over

static bool FnDrawMaterialQuad(C4PropList * _this, C4String *szMaterial, long iX1, long iY1, long iX2, long iY2, long iX3, long iY3, long iX4, long iY4, const C4Value& draw_mode)
{
	const char *szMat = FnStringPar(szMaterial);

	const char *szBackMat = nullptr;
	bool fBridge = false;
	if (draw_mode.GetType() == C4V_Int)
	{
		// Default behaviour: Default background material
		const int draw_mode_value = draw_mode.getInt();
		switch(draw_mode_value)
		{
		case DMQ_Sky: break;
		case DMQ_Sub: szBackMat = "Tunnel"; break; // TODO: Go via DefaultBkgMat
		case DMQ_Bridge: fBridge = true; break;
		}
	}
	else if (draw_mode.GetType() == C4V_String)
	{
		szBackMat = FnStringPar(draw_mode.getStr());
	}

	return !! C4Game::Active().Landscape.DrawQuad(iX1, iY1, iX2, iY2, iX3, iY3, iX4, iY4, szMat, szBackMat, fBridge);
}

static bool FnSetFilmView(C4PropList * _this, long iToPlr)
{
	// check player
	if (!ValidPlr(iToPlr) && iToPlr != NO_OWNER) return false;
	// real switch in replays only
	if (!C4Application::Instance().Control.isReplay()) return true;
	// set new target plr
	if (C4Viewport *vp = C4Application::Instance().Viewports.GetFirstViewport()) vp->Init(iToPlr, true);
	// done, always success (sync)
	return true;
}

static bool FnAddMsgBoardCmd(C4PropList * _this, C4String *pstrCommand, C4String *pstrScript)
{
	// safety
	if (!pstrCommand || !pstrScript) return false;
	// add command
	C4Game::Active().MessageInput.AddCommand(FnStringPar(pstrCommand), FnStringPar(pstrScript));
	return true;
}

static bool FnSetGameSpeed(C4PropList * _this, long iSpeed)
{
	// safety
	if (iSpeed) if (!Inside<long>(iSpeed, 0, 1000)) return false;
	if (!iSpeed) iSpeed = 38;
	// set speed, restart timer
	C4Application::Instance().SetGameTickDelay(1000 / iSpeed);
	return true;
}

static C4ValueArray* FnSimFlight(C4Landscape &land, C4PropList * _this, int X, int Y, Nillable<int> pvrXDir, Nillable<int> pvrYDir, Nillable<int> pviDensityMin, Nillable<int> pviDensityMax, Nillable<int> pviIter, int precision)
{
	if (!precision) precision = 10;
	// check and set parameters
	MakeAbsCoordinates(_this, X, Y);
	int XDir = pvrXDir.IsNil() && Object(_this) ? fixtoi(Object(_this)->xdir, precision) : static_cast<int>(pvrXDir);
	int YDir = pvrXDir.IsNil() && Object(_this) ? fixtoi(Object(_this)->ydir, precision) : static_cast<int>(pvrYDir);

	int iDensityMin = pviDensityMin.IsNil() ? C4M_Solid : static_cast<int>(pviDensityMin);
	int iDensityMax = pviDensityMax.IsNil() ? 100 : static_cast<int>(pviDensityMax);
	int iIter = pviIter.IsNil() ? -1 : static_cast<int>(pviIter);
	
	// convert to C4Real
	C4Real x = itofix(X), y = itofix(Y),
		xdir = itofix(XDir, precision), ydir = itofix(YDir, precision);

	// simulate
	if (!SimFlight(land, x, y, xdir, ydir, iDensityMin, iDensityMax, iIter))
	{
		iIter *= -1;
	}

	// write results to array
	C4ValueArray *pResults = new C4ValueArray(5);
	pResults->SetItem(0, C4VInt(fixtoi(x)));
	pResults->SetItem(1, C4VInt(fixtoi(y)));
	pResults->SetItem(2, C4VInt(fixtoi(xdir * precision)));
	pResults->SetItem(3, C4VInt(fixtoi(ydir * precision)));
	pResults->SetItem(4, C4VInt(iIter));
	return pResults;
}

// undocumented!
static long FnLoadScenarioSection(C4PropList * _this, C4String *pstrSection, long dwFlags)
{
	// safety
	const char *szSection;
	if (!pstrSection || !*(szSection=FnStringPar(pstrSection))) return false;
	// try to load it
	return C4Game::Active().LoadScenarioSection(szSection, dwFlags);
}

static bool FnSetViewOffset(C4PropList * _this, long player_nr, long iX, long iY)
{
	if (!ValidPlr(player_nr)) return false;
	// get player viewport
	C4Viewport *pView = C4Application::Instance().Viewports.GetViewport(player_nr);
	if (!pView) return true; // sync safety
	// set
	pView->SetViewOffset(iX, iY);
	// ok
	return true;
}

// undocumented!
static bool FnSetPreSend(C4PropList * _this, long iToVal, C4String *pNewName)
{
	if (!C4Application::Instance().Control.isNetwork()) return true;
	// dbg: manual presend
	const char *szClient = FnStringPar(pNewName);
	if (!szClient || !*szClient || WildcardMatch(szClient, C4Game::Active().Clients.getLocalName()))
	{
		C4Application::Instance().Control.Network.setTargetFPS(iToVal);
		C4Application::Instance().GraphicsSystem.FlashMessage(FormatString("TargetFPS: %ld", iToVal).c_str());
	}
	return true;
}

static long FnGetPlayerID(C4PlayerList &players, C4PropList * _this, long player_nr)
{
	C4Player *player = players.Get(player_nr);
	return player ? player->ID : 0;
}

static long FnGetPlayerTeam(C4PlayerList &players, C4PropList *, long number)
{
	return players.GetPlayerTeam(number);
}

static bool FnSetPlayerTeam(C4PropList * _this, long player_nr, long idNewTeam, bool fNoCalls)
{
	// no team changing in league games
	if (C4Game::Active().Parameters.isLeague()) return false;
	// get player
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player) return false;
	C4PlayerInfo *pPlrInfo = player->GetInfo();
	if (!pPlrInfo) return false;
	// already in that team?
	if (player->Team == idNewTeam) return true;
	// ask team setting if it's allowed (also checks for valid team)
	if (!C4Game::Active().Teams.IsJoin2TeamAllowed(idNewTeam, pPlrInfo->GetType())) return false;
	// ask script if it's allowed
	if (!fNoCalls)
	{
		if (!!C4Game::Active().GRBroadcast(PSF_RejectTeamSwitch, &C4AulParSet(player_nr, idNewTeam), true, true))
			return false;
	}
	// exit previous team
	C4Team *pOldTeam = C4Game::Active().Teams.GetTeamByPlayerID(player->ID);
	int32_t idOldTeam = 0;
	if (pOldTeam)
	{
		idOldTeam = pOldTeam->GetID();
		pOldTeam->RemovePlayerByID(player->ID);
	}
	// enter new team
	if (idNewTeam)
	{
		C4Team *pNewTeam = C4Game::Active().Teams.GetGenerateTeamByID(idNewTeam);
		if (pNewTeam)
		{
			pNewTeam->AddPlayer(*pPlrInfo, true);
			idNewTeam = pNewTeam->GetID();
		}
		else
		{
			// unknown error
			player->Team = idNewTeam = 0;
		}
	}
	// update hositlities if this is not a "silent" change
	if (!fNoCalls)
	{
		player->SetTeamHostility();
	}
	// do callback to reflect change in scenario
	if (!fNoCalls)
		C4Game::Active().GRBroadcast(PSF_OnTeamSwitch, &C4AulParSet(player_nr, idNewTeam, idOldTeam), true);
	return true;
}

// undocumented!
static C4PropList *FnGetScriptPlayerExtraID(C4PropList * _this, long player_number)
{
	C4Player *plr = C4Game::Active().Players.Get(player_number);
	if (!plr) return nullptr;
	C4PlayerInfo *info = plr->GetInfo();
	if (!info) return nullptr;
	return C4Id2Def(info->GetScriptPlayerExtraID());
}

// undocumented!
static long FnGetTeamConfig(C4PropList * _this, long iConfigValue)
{
	// query value
	switch (iConfigValue)
	{
	case C4TeamList::TEAM_Custom:               return C4Game::Active().Teams.IsCustom();
	case C4TeamList::TEAM_Active:               return C4Game::Active().Teams.IsMultiTeams();
	case C4TeamList::TEAM_AllowHostilityChange: return C4Game::Active().Teams.IsHostilityChangeAllowed();
	case C4TeamList::TEAM_Dist:                 return C4Game::Active().Teams.GetTeamDist();
	case C4TeamList::TEAM_AllowTeamSwitch:      return C4Game::Active().Teams.IsTeamSwitchAllowed();
	case C4TeamList::TEAM_AutoGenerateTeams:    return C4Game::Active().Teams.IsAutoGenerateTeams();
	case C4TeamList::TEAM_TeamColors:           return C4Game::Active().Teams.IsTeamColors();
	}
	// undefined value
	DebugLogF("GetTeamConfig: Unknown config value: %ld", iConfigValue);
	return 0;
}

static C4String *FnGetTeamName(C4PropList * _this, long iTeam)
{
	C4Team *pTeam = C4Game::Active().Teams.GetTeamByID(iTeam);
	if (!pTeam) return nullptr;
	return String(pTeam->GetName());
}

static long FnGetTeamColor(C4PropList * _this, long iTeam)
{
	C4Team *pTeam = C4Game::Active().Teams.GetTeamByID(iTeam);
	return pTeam ? pTeam->GetColor() : 0u;
}

static long FnGetTeamByIndex(C4PropList * _this, long iIndex)
{
	C4Team *pTeam = C4Game::Active().Teams.GetTeamByIndex(iIndex);
	return pTeam ? pTeam->GetID() : 0;
}

static long FnGetTeamCount(C4PropList * _this)
{
	return C4Game::Active().Teams.GetTeamCount();
}

// undocumented!
static bool FnInitScenarioPlayer(C4PropList * _this, long player_nr, long team_id)
{
	C4Player *player = C4Game::Active().Players.Get(player_nr);
	if (!player) return false;
	return player->ScenarioAndTeamInit(team_id);
}

static bool FnSetScoreboardData(C4PropList * _this, long iRowID, long iColID, C4String *pText, long iData)
{
	C4Game::Active().Scoreboard.SetCell(iColID, iRowID, pText ? pText->GetCStr() : nullptr, iData);
	return true;
}

// undocumented!
static C4String *FnGetScoreboardString(C4PropList * _this, long iRowID, long iColID)
{
	return String(C4Game::Active().Scoreboard.GetCellString(iColID, iRowID));
}

// undocumented!
static int32_t FnGetScoreboardData(C4PropList * _this, long iRowID, long iColID)
{
	return C4Game::Active().Scoreboard.GetCellData(iColID, iRowID);
}

static bool FnDoScoreboardShow(C4PropList * _this, long change, long iForPlr)
{
	C4Player *player;
	if (iForPlr)
	{
		// abort if the specified player is not local - but always return if the player exists,
		// to ensure sync safety
		if (!(player = C4Game::Active().Players.Get(iForPlr-1))) return false;
		if (!player->LocalControl) return true;
	}
	C4Game::Active().Scoreboard.DoDlgShow(change, false);
	return true;
}

static bool FnSortScoreboard(C4PropList * _this, long iByColID, bool fReverse)
{
	return C4Game::Active().Scoreboard.SortBy(iByColID, !!fReverse);
}

// undocumented!
static bool FnAddEvaluationData(C4PropList * _this, C4String *pText, long player_id)
{
	// safety
	if (!pText) return false;
	if (!pText->GetCStr()) return false;
	if (player_id && !C4Game::Active().PlayerInfos.GetPlayerInfoByID(player_id)) return false;
	// add data
	C4Game::Active().RoundResults.AddCustomEvaluationString(pText->GetCStr(), player_id);
	return true;
}

// undocumented!
static void FnHideSettlementScoreInEvaluation(C4PropList * _this, bool fHide)
{
	C4Game::Active().RoundResults.HideSettlementScore(fHide);
}

static bool FnCustomMessage(C4PropList * _this, C4String *pMsg, C4Object *pObj, Nillable<long> iOwner, long iOffX, long iOffY, long dwClr, C4ID idDeco, C4PropList *pSrc, long dwFlags, long iHSize)
{
	// safeties: for global messages pSrc needs to be object/definition. For object-local messages, any proplist is OK
	if (pSrc)
		if (!pSrc->GetDef() && !pSrc->GetObject() && !pSrc->GetPropertyPropList(P_Source) && !pObj) return false;
	if (!pMsg) return false;
	if (pObj && !pObj->Status) return false;
	const char *szMsg = pMsg->GetCStr();
	if (!szMsg) return false;
	if (idDeco && !C4Id2Def(idDeco)) return false;
	if (iOwner.IsNil()) iOwner = NO_OWNER;
	// only one positioning flag per direction allowed
	uint32_t hpos = dwFlags & (C4GM_Left | C4GM_HCenter | C4GM_Right);
	uint32_t vpos = dwFlags & (C4GM_Top | C4GM_VCenter | C4GM_Bottom);
	if (((hpos | (hpos-1)) + 1)>>1 != hpos)
	{
		throw C4AulExecError("CustomMessage: Only one horizontal positioning flag allowed");
	}
	if (((vpos | (vpos-1)) + 1)>>1 != vpos)
	{
		throw C4AulExecError("CustomMessage: Only one vertical positioning flag allowed");
	}
	// message color
	if (!dwClr) dwClr = 0xffffffff;
	else dwClr = (dwClr&0xffffff) | (0xff000000u - uint32_t(dwClr|0xff000000)); // message internals use inverted alpha channel
	// message type
	int32_t iType;
	if (pObj)
		if (iOwner != NO_OWNER)
			iType = C4GM_TargetPlayer;
		else
			iType = C4GM_Target;
	else if (iOwner != NO_OWNER)
		iType = C4GM_GlobalPlayer;
	else
		iType = C4GM_Global;
	// remove speech?
	std::string sMsg = szMsg;
	if (dwFlags & C4GM_DropSpeech) SplitAtChar(sMsg, '$');
	// create it!
	return C4Game::Active().Messages.New(iType, sMsg.c_str(), pObj, iOwner, iOffX, iOffY, (uint32_t)dwClr, idDeco, pSrc, dwFlags, iHSize);
}

static int FnGuiOpen(C4PropList * _this, C4PropList *menu)
{
	C4ScriptGuiWindow *window = new C4ScriptGuiWindow;

	C4Game::Active().ScriptGuiRoot->AddChild(window);

	if (!window->CreateFromPropList(menu, true))
	{
		C4Game::Active().ScriptGuiRoot->RemoveChild(window, false);
		return 0;
	}

	return window->GetID();
}

static bool FnGuiUpdateTag(C4PropList * _this, C4String *tag, int32_t guiID, int32_t childID, C4Object *target)
{
	C4ScriptGuiWindow *window = C4Game::Active().ScriptGuiRoot->GetChildByID(guiID);
	if (!window) return false;
	if (childID) // note: valid child IDs are always non-zero
	{
		C4ScriptGuiWindow *subwindow = window->GetSubWindow(childID, target);
		if (!subwindow) return false;
		subwindow->SetTag(tag);
		return true;
	}
	window->SetTag(tag);
	return true;
}

static bool FnGuiClose(C4PropList *_this, int32_t guiID, int32_t childID, C4Object *target)
{
	C4ScriptGuiWindow *window = C4Game::Active().ScriptGuiRoot->GetChildByID(guiID);
	if (!window) return false;
	if (childID) // note: valid child IDs are always non-zero
	{
		C4ScriptGuiWindow *subwindow = window->GetSubWindow(childID, target);
		if (!subwindow) return false;
		subwindow->Close();
		return true;
	}
	window->Close();
	return true;
}

static bool FnGuiUpdate(C4PropList *_this, C4PropList *update, int32_t guiID, int32_t childID, C4Object *target)
{
	if (!update) return false;
	C4ScriptGuiWindow *window = C4Game::Active().ScriptGuiRoot->GetChildByID(guiID);
	if (!window) return false;
	if (childID) // note: valid child IDs are always non-zero
	{
		C4ScriptGuiWindow *subwindow = window->GetSubWindow(childID, target);
		if (!subwindow) return false;
		subwindow->CreateFromPropList(update, false, true);
		return true;
	}
	window->CreateFromPropList(update, false, true);
	return true;
}

// undocumented!
static bool FnPauseGame(C4PropList * _this, bool fToggle)
{
	// not in replay (film)
	if (C4Application::Instance().Control.isReplay()) return true;
	// script method for halting game (for films)
	if (fToggle)
		C4Application::Instance().Console.TogglePause();
	else
		C4Application::Instance().Console.DoHalt();
	return true;
}

static bool FnSetNextScenario(C4PropList * _this, C4String *szNextMission, C4String *szNextMissionText, C4String *szNextMissionDesc)
{
	if (!szNextMission || szNextMission->GetData().empty())
	{
		// param empty: clear next mission
		C4Game::Active().NextMission.clear();
		C4Game::Active().NextMissionText.clear();
	}
	else
	{
		// set next mission, button and button desc if given
		C4Game::Active().NextMission = szNextMission->GetData();
		if (szNextMissionText && szNextMissionText->GetCStr())
		{
			C4Game::Active().NextMissionText = szNextMissionText->GetData();
		}
		else
		{
			C4Game::Active().NextMissionText = LoadResStr("IDS_BTN_NEXTMISSION");
		}
		if (szNextMissionDesc && szNextMissionDesc->GetCStr())
		{
			C4Game::Active().NextMissionDesc = szNextMissionDesc->GetData();
		}
		else
		{
			C4Game::Active().NextMissionDesc = LoadResStr("IDS_DESC_NEXTMISSION");
		}
	}
	return true;
}

static long FnGetPlayerControlState(C4PropList * _this, long player_nr, long iControl, bool fMovedState)
{
	// get control set to check
	C4PlayerControl *pCheckCtrl = nullptr;
	if (player_nr != NO_OWNER)
	{
		C4Player *player = C4Game::Active().Players.Get(player_nr);
		if (player)
		{
			pCheckCtrl = &(player->Control);
		}
	}
	// invalid player or no controls
	if (!pCheckCtrl) return 0;
	// query control
	const C4PlayerControl::CSync::ControlDownState *pControlState = pCheckCtrl->GetControlDownState(iControl);
	// no state means not down
	if (!pControlState) return 0;
	// otherwise take either down-value or moved-value
	return fMovedState ? pControlState->MovedState.iStrength : pControlState->DownState.iStrength;
}

// undocumented!
static bool FnSetPlayerControlEnabled(C4PropList * _this, long iplr, long ctrl, bool is_enabled)
{
	// get control set to check
	C4PlayerControl *plrctrl = nullptr;
	if (iplr != NO_OWNER)
	{
		C4Player *plr = C4Game::Active().Players.Get(iplr);
		if (plr)
		{
			plrctrl = &(plr->Control);
		}
	}
	// invalid player or no controls
	if (!plrctrl) return false;
	// invalid control
	if (ctrl >= int32_t(C4Game::Active().PlayerControlDefs.GetCount())) return false;
	// query
	return plrctrl->SetControlDisabled(ctrl, !is_enabled);
}

// undocumented!
static bool FnGetPlayerControlEnabled(C4PropList * _this, long iplr, long ctrl)
{
	// get control set to check
	C4PlayerControl *plrctrl = nullptr;
	if (iplr != NO_OWNER)
	{
		C4Player *plr = C4Game::Active().Players.Get(iplr);
		if (plr)
		{
			plrctrl = &(plr->Control);
		}
	}
	// invalid player or no controls
	if (!plrctrl) return false;
	return !plrctrl->IsControlDisabled(ctrl);
}

// undocumented!
static C4String *FnGetPlayerControlAssignment(C4PropList * _this, long player, long control, bool human_readable, bool short_name)
{
	// WARNING: As many functions returning strings, the result is not sync safe!
	// "" is returned for invalid controls to make the obvious if (GetPlayerControlAssignmentName(...)) not cause a sync loss
	// get desired assignment from parameters
	C4Player *plr = C4Game::Active().Players.Get(player);
	if (!plr) return nullptr; // invalid player
	if (!plr->ControlSet) return String(""); // player has no control (remote player)
	C4PlayerControlAssignment *assignment = plr->ControlSet->GetAssignmentByControl(control);
	if (!assignment) return String("");
	// get assignment as readable string
	return String(assignment->GetKeysAsString(human_readable, short_name).c_str());
}

// strength: 0-1000, length: milliseconds
static bool FnPlayRumble(C4PropList * _this, long player, long strength, long length)
{
	// Check parameters.
	if (strength <= 0 || strength > 1000) return false;
	if (length <= 0) return false;
	// NO_OWNER: play rumble for all players (e.g. earthquakes)
	if (player == NO_OWNER)
	{
		for (C4Player *plr = C4Game::Active().Players.First; plr; plr=plr->Next)
			if (plr->Number != NO_OWNER) // can't happen, but would be a crash if it did...
				FnPlayRumble(_this, plr->Number, strength, length);
		return true;
	}
	C4Player *plr = C4Game::Active().Players.Get(player);
	if (!plr) return false;
	if (plr->pGamepad)
		plr->pGamepad->PlayRumble(strength / 1000.f, length);
	// We can't return whether the rumble was actually played.
	return true;
}

static bool FnStopRumble(C4PropList * _this, long player)
{
	// NO_OWNER: stop rumble for all players
	// Not sure whether this makes sense to do - mainly provided for symmetry with PlayRumble().
	if (player == NO_OWNER)
	{
		for (C4Player *plr = C4Game::Active().Players.First; plr; plr=plr->Next)
			if (plr->Number != NO_OWNER) // can't happen, but would be a crash if it did...
				FnStopRumble(_this, plr->Number);
		return true;
	}
	C4Player *plr = C4Game::Active().Players.Get(player);
	if (!plr) return false;
	if (plr->pGamepad)
		plr->pGamepad->StopRumble();
	return true;
}

static int32_t FnGetStartupPlayerCount(C4PropList * _this)
{
	// returns number of players when game was initially started
	return C4Game::Active().StartupPlayerCount;
}

static int32_t FnGetStartupTeamCount(C4PropList * _this)
{
	// returns number of non-empty teams when game was initially started
	return C4Game::Active().StartupTeamCount;
}

static bool FnGainScenarioAchievement(C4PropList * _this, C4String *achievement_name, Nillable<long> avalue, Nillable<long> player, C4String *for_scenario)
{
	// safety
	if (!achievement_name || achievement_name->GetData().empty()) return false;
	// default parameter
	long value = avalue.IsNil() ? 1 : (long)avalue;
	// gain achievement
	bool result = true;
	if (!player.IsNil() && player != NO_OWNER)
	{
		C4Player *plr = C4Game::Active().Players.Get(player);
		if (!plr) return false;
		result = plr->GainScenarioAchievement(achievement_name->GetCStr(), value, for_scenario ? for_scenario->GetCStr() : nullptr);
	}
	else
	{
		for (C4Player *plr = C4Game::Active().Players.First; plr; plr = plr->Next)
			if (!plr->GainScenarioAchievement(achievement_name->GetCStr(), value, for_scenario ? for_scenario->GetCStr() : nullptr))
				result = false;
	}
	return result;
}

static long FnGetPXSCount(C4PropList * _this, Nillable<long> iMaterial, Nillable<long> iX0, Nillable<long> iY0, Nillable<long> iWdt, Nillable<long> iHgt)
{
	if (iX0.IsNil())
	{
		// Search everywhere
		// All materials everywhere
		if (iMaterial.IsNil() || iMaterial == MNone) return C4Game::Active().Simulation.PXS.GetCount();
		// Specific material everywhere
		return C4Game::Active().Simulation.PXS.GetCount(iMaterial);
	}
	else
	{
		// Material in area; offset by caller
		int32_t x = iX0, y = iY0;
		MakeAbsCoordinates(_this, x, y);
		return C4Game::Active().Simulation.PXS.GetCount(iMaterial.IsNil() ? MNone : static_cast<int32_t>(iMaterial), x, y, iWdt, iHgt);
	}
}

static C4String *FnGetTranslatedString(C4PropList * _this, const C4Value & string_data)
{
	// Resolve proplists containing localized strings to the current localization
	return C4Game::Active().GetTranslatedString(string_data, nullptr, false);
}

extern C4ScriptConstDef C4ScriptGameConstMap[];
extern C4ScriptFnDef C4ScriptGameFnMap[];

static void RegisterGameConstants(C4AulScriptEngine *pEngine)
{
	// add all def constants (all Int)
	for (C4ScriptConstDef *pCDef = &C4ScriptGameConstMap[0]; pCDef->Identifier; pCDef++)
	{
		assert(pCDef->ValType == C4V_Int); // only int supported currently
		pEngine->RegisterGlobalConstant(pCDef->Identifier, C4VInt(pCDef->Data));
	}
}

static void RegisterParticleProviders(C4PropListStatic *p)
{
#define F(f) ::AddFunc(p, #f, Fn##f)
	F(PV_Linear);
	F(PV_Random);
	F(PV_Direction);
	F(PV_Step);
	F(PV_Speed);
	F(PV_Wind);
	F(PV_Gravity);
	F(PV_Sin);
	F(PV_Cos);
	F(PC_Die);
	F(PC_Bounce);
	F(PC_Stop);
#undef F
}

// Only expose natives that can run with no game or application.
void InitSimulationFunctionMap(C4Simulation &simulation)
{
	auto scope = simulation.Scripts.Activate();
	RegisterGameConstants(&simulation.Scripts);
	auto *p = simulation.Scripts.GetPropList();
	InitSimulationObjectFunctions(simulation);
	AddBoundFunc(p, "GetCrew", simulation.Players, FnGetCrew);
	AddBoundFunc(p, "GetCrewCount", simulation.Players, FnGetCrewCount);
	AddBoundFunc(p, "GetMaterialVal", simulation.MaterialMap, FnGetMaterialVal);
	AddBoundFunc(p, "GetTexture", simulation, FnGetTexture);
	AddBoundFunc(p, "GetAverageTextureColor", simulation.TextureMap, FnGetAverageTextureColor);
	RegisterParticleProviders(p);
	for (auto *def = C4ScriptGameFnMap; def->Identifier; ++def)
		if (std::string_view(def->Identifier) == "PV_KeyFrames") new C4AulDefFunc(p, def);

	// There are no viewports or audio devices in a standalone world.
	AddFunc(p, "Sound", +[](C4PropList *, C4String *, bool, Nillable<long>, Nillable<long>, long, long, long, C4PropList *)
	{
		return true;
	});
	static C4ScriptFnDef message{"Message", true, C4V_Bool, {C4V_String, C4V_Any, C4V_Any, C4V_Any,
		C4V_Any, C4V_Any, C4V_Any, C4V_Any, C4V_Any, C4V_Any},
		[](C4PropList *self, C4Value *args) { return C4VBool(Object(self) && args[0].getStr()); }};
	new C4AulDefFunc(p, &message);
	AddBoundFunc(p, "InsertMaterial", simulation.Landscape, FnInsertMaterial);
	AddBoundFunc(p, "GBackSemiSolid", simulation.Landscape, FnGBackSemiSolid);
	AddBoundFunc(p, "GBackLiquid", simulation.Landscape, FnGBackLiquid);
	AddBoundFunc(p, "GBackSky", simulation.Landscape, FnGBackSky);
	AddFunc(p, "GetDefCoreVal", FnGetDefCoreVal);
#ifdef USE_CONSOLE
	AddFunc(p, "CreateParticle", FnCreateParticle);
#endif
	AddBoundFunc(p, "GetPathLength", simulation, FnGetPathLength);
	RegisterObjectSearch(simulation);
	AddBoundFunc(p, "GetPlayerCount", simulation.Players, FnGetPlayerCount);
	AddBoundFunc(p, "GetPlayerByIndex", simulation.Players, FnGetPlayerByIndex);
	AddBoundFunc(p, "GetPlayerTeam", simulation.Players, FnGetPlayerTeam);
	AddBoundFunc(p, "Hostile", simulation.Players, FnHostile);
	AddBoundFunc(p, "GBackSolid", simulation.Landscape, FnGBackSolid);
	AddBoundFunc(p, "GetMaterial", simulation.Landscape, FnGetMaterial);
	AddBoundFunc(p, "PathFree2", simulation.Landscape, FnPathFree2);
	AddBoundFunc(p, "PathFree", simulation.Landscape, FnPathFree);
	AddFunc(p, "GetX", FnGetX);
	AddFunc(p, "GetY", FnGetY);
	AddBoundFunc(p, "CreateObject", simulation, FnCreateObject<true, true>);
	AddBoundFunc(p, "CreateObjectAbove", simulation, FnCreateObject<false, true>);
	AddBoundFunc(p, "LandscapeWidth", simulation.Landscape, FnLandscapeWidth);
	AddBoundFunc(p, "LandscapeHeight", simulation.Landscape, FnLandscapeHeight);
	AddBoundFunc(p, "LandscapeWrapX", simulation.Landscape, FnLandscapeWrapX);
	AddBoundFunc(p, "LandscapeWrapY", simulation.Landscape, FnLandscapeWrapY);
	AddBoundFunc(p, "GetGravity", simulation.Landscape, FnGetGravity);
	AddBoundFunc(p, "SetGravity", simulation.Landscape, FnSetGravity);
	AddBoundFunc(p, "GetWind", simulation, FnGetWind);
	AddBoundFunc(p, "Material", simulation.MaterialMap, FnMaterial);
	AddBoundFunc(p, "GetMaterialCount", simulation, FnGetMaterialCount);
	AddBoundFunc(p, "MaterialName", simulation.MaterialMap, FnMaterialName);
}

void InitGameFunctionMap(C4Simulation &simulation)
{
	auto *pEngine = &simulation.Scripts;
	auto scope = pEngine->Activate();
	RegisterGameConstants(pEngine);
	C4PropListStatic * p = pEngine->GetPropList();
	RegisterObjectSearch(simulation);
	// add all def script funcs
	for (C4ScriptFnDef *pDef = &C4ScriptGameFnMap[0]; pDef->Identifier; pDef++)
		new C4AulDefFunc(p, pDef);
#define F(f) ::AddFunc(p, #f, Fn##f)
	F(GetX);
	F(GetY);
	F(GetDefinition);
	F(GetDefinitionGroupPath);
	AddBoundFunc(p, "GetPlayerName", simulation.Players, FnGetPlayerName);
	AddBoundFunc(p, "GetPlayerType", simulation.Players, FnGetPlayerType);
	AddBoundFunc(p, "GetPlayerColor", simulation.Players, FnGetPlayerColor);
	F(GetPlrClonkSkin);
	AddBoundFunc(p, "CreateObject", simulation, FnCreateObject<true, false>);
	AddBoundFunc(p, "CreateObjectAbove", simulation, FnCreateObject<false, false>);
	F(CreateConstruction);
	F(FindConstructionSite);
	F(CheckConstructionSite);
	F(Sound);
	F(SoundAt);
	F(ChangeSoundModifier);
	F(SetGlobalSoundModifier);
	F(Music);
	F(MusicLevel);
	F(SetPlayList);
	F(SetPlrView);
	F(SetPlrKnowledge);
	F(GetPlrViewMode);
	F(ResetCursorView);
	F(GetPlrView);
	AddBoundFunc(p, "GetWealth", simulation.Players, FnGetWealth);
	AddBoundFunc(p, "SetWealth", simulation.Players, FnSetWealth);
	AddBoundFunc(p, "DoPlayerScore", simulation.Players, FnDoPlayerScore);
	AddBoundFunc(p, "GetPlayerScore", simulation.Players, FnGetPlayerScore);
	AddBoundFunc(p, "GetPlayerScoreGain", simulation.Players, FnGetPlayerScoreGain);
	AddBoundFunc(p, "GetWind", simulation, FnGetWind);
	InitSimulationFunctions(*pEngine, simulation.Clock, simulation.Weather, [](C4Weather &weather) { weather.SetSeasonGamma(); });
	F(ShakeFree);
	F(DigFree);
	F(DigFreeRect);
	F(ClearFreeRect);
	AddBoundFunc(p, "Hostile", simulation.Players, FnHostile);
	F(SetHostility);
	F(PlaceVegetation);
	F(PlaceAnimal);
	F(GameOver);
	AddBoundFunc(p, "GetHiRank", simulation.Players, FnGetHiRank);
	AddBoundFunc(p, "GetCrew", simulation.Players, FnGetCrew);
	AddBoundFunc(p, "GetCrewCount", simulation.Players, FnGetCrewCount);
	AddBoundFunc(p, "GetPlayerCount", simulation.Players, FnGetPlayerCount);
	AddBoundFunc(p, "GetPlayerByIndex", simulation.Players, FnGetPlayerByIndex);
	F(EliminatePlayer);
	F(SurrenderPlayer);
	F(GetLeagueScore);
	F(SetLeaguePerformance);
	F(SetLeagueProgressData);
	F(GetLeagueProgressData);
	F(CreateScriptPlayer);
	F(GetCursor);
	F(GetViewCursor);
	F(SetCursor);
	F(SetViewCursor);
	AddBoundFunc(p, "GetMaterial", simulation.Landscape, FnGetMaterial);
	AddBoundFunc(p, "GetBackMaterial", simulation.Landscape, FnGetBackMaterial);
	AddBoundFunc(p, "GetTexture", simulation, FnGetTexture);
	AddBoundFunc(p, "GetBackTexture", simulation, FnGetBackTexture);
	AddBoundFunc(p, "GetAverageTextureColor", simulation.TextureMap, FnGetAverageTextureColor);
	AddBoundFunc(p, "GetMaterialCount", simulation, FnGetMaterialCount);
	AddBoundFunc(p, "GBackSolid", simulation.Landscape, FnGBackSolid);
	AddBoundFunc(p, "GBackSemiSolid", simulation.Landscape, FnGBackSemiSolid);
	AddBoundFunc(p, "GBackLiquid", simulation.Landscape, FnGBackLiquid);
	AddBoundFunc(p, "GBackSky", simulation.Landscape, FnGBackSky);
	AddBoundFunc(p, "Material", simulation.MaterialMap, FnMaterial);
	F(BlastFree);
	AddBoundFunc(p, "InsertMaterial", simulation.Landscape, FnInsertMaterial);
	F(CanInsertMaterial);
	F(ExecutePXS);
	AddBoundFunc(p, "LandscapeWrapX", simulation.Landscape, FnLandscapeWrapX);
	AddBoundFunc(p, "NormalizeX", simulation.Landscape, FnNormalizeX);
	AddBoundFunc(p, "WorldDeltaX", simulation.Landscape, FnWorldDeltaX);
	AddBoundFunc(p, "LandscapeWrapY", simulation.Landscape, FnLandscapeWrapY);
	AddBoundFunc(p, "NormalizeY", simulation.Landscape, FnNormalizeY);
	AddBoundFunc(p, "WorldDeltaY", simulation.Landscape, FnWorldDeltaY);
	AddBoundFunc(p, "WorldDistance", simulation.Landscape, FnWorldDistance);
	AddBoundFunc(p, "WorldAngle", simulation.Landscape, FnWorldAngle);
	AddBoundFunc(p, "LandscapeWidth", simulation.Landscape, FnLandscapeWidth);
	AddBoundFunc(p, "LandscapeHeight", simulation.Landscape, FnLandscapeHeight);
	F(SetAmbientBrightness);
	F(GetAmbientBrightness);
	F(SetPlayerZoomByViewRange);
	F(GetPlayerZoomLimits);
	F(SetPlayerZoom);
	F(SetPlayerViewLock);
	F(DoBaseMaterial);
	F(DoBaseProduction);
	F(GainScenarioAccess);
	F(IsNetwork);
	F(IsEditor);
	F(GetLeague);
	::AddFunc(p, "TestMessageBoard", FnTestMessageBoard, false);
	::AddFunc(p, "CallMessageBoard", FnCallMessageBoard, false);
	::AddFunc(p, "AbortMessageBoard", FnAbortMessageBoard, false);
	F(SetFoW);
	F(SetMaxPlayer);
	AddBoundFunc(p, "Object", simulation.Objects, FnObject);
	F(GetTime);
	F(GetScenarioAccess);
	AddBoundFunc(p, "MaterialName", simulation.MaterialMap, FnMaterialName);
	F(DrawMap);
	F(DrawDefMap);
	F(CreateParticle);
	F(ClearParticles);
	F(SetSky);
	F(SetSkyAdjust);
	F(SetMatAdjust);
	F(GetSkyAdjust);
	F(GetMatAdjust);
	F(SetSkyParallax);
	F(ReloadDef);
	F(ReloadParticle);
	F(SetGamma);
	F(ResetGamma);
	F(AddFragmentShader);
	F(RemoveShader);
	F(DrawMaterialQuad);
	F(SetFilmView);
	F(AddMsgBoardCmd);
	::AddFunc(p, "SetGameSpeed", FnSetGameSpeed, false);
	::AddFunc(p, "DrawMatChunks", FnDrawMatChunks, false);
	AddBoundFunc(p, "GetPathLength", simulation, FnGetPathLength);
	F(SetTextureIndex);
	F(RemoveUnusedTexMapEntries);
	AddBoundFunc(p, "SimFlight", simulation.Landscape, FnSimFlight);
	F(LoadScenarioSection);
	F(SetViewOffset);
	::AddFunc(p, "SetPreSend", FnSetPreSend, false);
	AddBoundFunc(p, "GetPlayerID", simulation.Players, FnGetPlayerID);
	AddBoundFunc(p, "GetPlayerTeam", simulation.Players, FnGetPlayerTeam);
	F(SetPlayerTeam);
	F(GetScriptPlayerExtraID);
	F(GetTeamConfig);
	F(GetTeamName);
	F(GetTeamColor);
	F(GetTeamByIndex);
	F(GetTeamCount);
	::AddFunc(p, "InitScenarioPlayer", FnInitScenarioPlayer, false);
	F(SetScoreboardData);
	::AddFunc(p, "GetScoreboardString", FnGetScoreboardString, false);
	::AddFunc(p, "GetScoreboardData", FnGetScoreboardData, false);
	F(DoScoreboardShow);
	F(SortScoreboard);
	F(AddEvaluationData);
	F(HideSettlementScoreInEvaluation);
	AddBoundFunc(p, "ExtractMaterialAmount", simulation.Landscape, FnExtractMaterialAmount);
	F(CustomMessage);
	F(GuiOpen);
	F(GuiUpdateTag);
	F(GuiClose);
	F(GuiUpdate);
	::AddFunc(p, "PauseGame", FnPauseGame, false);
	AddBoundFunc(p, "PathFree", simulation.Landscape, FnPathFree);
	AddBoundFunc(p, "PathFree2", simulation.Landscape, FnPathFree2);
	F(SetNextScenario);
	F(GetPlayerControlState);
	F(SetPlayerControlEnabled);
	F(GetPlayerControlEnabled);
	F(GetPlayerControlAssignment);
	F(PlayRumble);
	F(StopRumble);
	F(GetStartupPlayerCount);
	F(GetStartupTeamCount);
	F(EditCursor);
	F(GainScenarioAchievement);
	F(GetPXSCount);
	F(GetPlrKnowledge);
	F(GetBaseMaterial);
	F(GetBaseProduction);
	F(GetDefCoreVal);
	F(GetObjectVal);
	F(GetObjectInfoCoreVal);
	F(GetScenarioVal);
	F(GetPlayerVal);
	F(GetPlayerInfoCoreVal);
	AddBoundFunc(p, "GetMaterialVal", simulation.MaterialMap, FnGetMaterialVal);
	F(SetPlrExtraData);
	F(GetPlrExtraData);
	RegisterParticleProviders(p);
	F(IncinerateLandscape);
	AddBoundFunc(p, "GetGravity", simulation.Landscape, FnGetGravity);
	AddBoundFunc(p, "SetGravity", simulation.Landscape, FnSetGravity);
	F(GetTranslatedString);
#undef F
}

C4ScriptConstDef C4ScriptGameConstMap[]=
{
	{ "NO_OWNER"                  ,C4V_Int,      NO_OWNER                   }, // invalid player number

	// material density
	{ "C4M_Vehicle"               ,C4V_Int,      C4M_Vehicle                },
	{ "C4M_Solid"                 ,C4V_Int,      C4M_Solid                  },
	{ "C4M_SemiSolid"             ,C4V_Int,      C4M_SemiSolid              },
	{ "C4M_Liquid"                ,C4V_Int,      C4M_Liquid                 },
	{ "C4M_Background"            ,C4V_Int,      C4M_Background             },

	// scoreboard
	{ "SBRD_Caption"              ,C4V_Int,      C4Scoreboard::TitleKey     }, // used to set row/coloumn headers

	// teams - constants for GetTeamConfig
	{ "TEAM_Custom"               ,C4V_Int,      C4TeamList::TEAM_Custom               },
	{ "TEAM_Active"               ,C4V_Int,      C4TeamList::TEAM_Active               },
	{ "TEAM_AllowHostilityChange" ,C4V_Int,      C4TeamList::TEAM_AllowHostilityChange },
	{ "TEAM_Dist"                 ,C4V_Int,      C4TeamList::TEAM_Dist                 },
	{ "TEAM_AllowTeamSwitch"      ,C4V_Int,      C4TeamList::TEAM_AllowTeamSwitch      },
	{ "TEAM_AutoGenerateTeams"    ,C4V_Int,      C4TeamList::TEAM_AutoGenerateTeams    },
	{ "TEAM_TeamColors"           ,C4V_Int,      C4TeamList::TEAM_TeamColors           },

	{ "C4FO_Not"                  ,C4V_Int,     C4FO_Not            },
	{ "C4FO_And"                  ,C4V_Int,     C4FO_And            },
	{ "C4FO_Or"                   ,C4V_Int,     C4FO_Or             },
	{ "C4FO_Exclude"              ,C4V_Int,     C4FO_Exclude        },
	{ "C4FO_InRect"               ,C4V_Int,     C4FO_InRect         },
	{ "C4FO_AtPoint"              ,C4V_Int,     C4FO_AtPoint        },
	{ "C4FO_AtRect"               ,C4V_Int,     C4FO_AtRect         },
	{ "C4FO_OnLine"               ,C4V_Int,     C4FO_OnLine         },
	{ "C4FO_Distance"             ,C4V_Int,     C4FO_Distance       },
	{ "C4FO_ID"                   ,C4V_Int,     C4FO_ID             },
	{ "C4FO_OCF"                  ,C4V_Int,     C4FO_OCF            },
	{ "C4FO_Category"             ,C4V_Int,     C4FO_Category       },
	{ "C4FO_Action"               ,C4V_Int,     C4FO_Action         },
	{ "C4FO_ActionTarget"         ,C4V_Int,     C4FO_ActionTarget   },
	{ "C4FO_Procedure"            ,C4V_Int,     C4FO_Procedure      },
	{ "C4FO_Container"            ,C4V_Int,     C4FO_Container      },
	{ "C4FO_AnyContainer"         ,C4V_Int,     C4FO_AnyContainer   },
	{ "C4FO_Owner"                ,C4V_Int,     C4FO_Owner          },
	{ "C4FO_Controller"           ,C4V_Int,     C4FO_Controller     },
	{ "C4FO_Func"                 ,C4V_Int,     C4FO_Func           },
	{ "C4FO_Layer"                ,C4V_Int,     C4FO_Layer          },
	{ "C4FO_InArray"              ,C4V_Int,     C4FO_InArray        },
	{ "C4FO_Property"             ,C4V_Int,     C4FO_Property       },
	{ "C4FO_AnyLayer"             ,C4V_Int,     C4FO_AnyLayer       },
	{ "C4FO_Cone"                 ,C4V_Int,     C4FO_Cone           },

	{ "MD_DragSource"             ,C4V_Int,     C4MC_MD_DragSource  },
	{ "MD_DropTarget"             ,C4V_Int,     C4MC_MD_DropTarget  },
	{ "MD_NoClick"                ,C4V_Int,     C4MC_MD_NoClick     },

	{ "C4SO_Reverse"              ,C4V_Int,     C4SO_Reverse        },
	{ "C4SO_Multiple"             ,C4V_Int,     C4SO_Multiple       },
	{ "C4SO_Distance"             ,C4V_Int,     C4SO_Distance       },
	{ "C4SO_Random"               ,C4V_Int,     C4SO_Random         },
	{ "C4SO_Speed"                ,C4V_Int,     C4SO_Speed          },
	{ "C4SO_Mass"                 ,C4V_Int,     C4SO_Mass           },
	{ "C4SO_Value"                ,C4V_Int,     C4SO_Value          },
	{ "C4SO_Func"                 ,C4V_Int,     C4SO_Func           },

	{ "C4SECT_SaveLandscape"      ,C4V_Int,      C4S_SAVE_LANDSCAPE },
	{ "C4SECT_SaveObjects"        ,C4V_Int,      C4S_SAVE_OBJECTS },
	{ "C4SECT_KeepEffects"        ,C4V_Int,      C4S_KEEP_EFFECTS },
	{ "C4SECT_ReinitScenario"     ,C4V_Int,      C4S_REINIT_SCENARIO },

	{ "TEAMID_New"                ,C4V_Int,      TEAMID_New },

	{ "MSG_NoLinebreak"           ,C4V_Int,      C4GM_NoBreak },
	{ "MSG_Bottom"                ,C4V_Int,      C4GM_Bottom },
	{ "MSG_Multiple"              ,C4V_Int,      C4GM_Multiple },
	{ "MSG_Top"                   ,C4V_Int,      C4GM_Top },
	{ "MSG_Left"                  ,C4V_Int,      C4GM_Left },
	{ "MSG_Right"                 ,C4V_Int,      C4GM_Right },
	{ "MSG_HCenter"               ,C4V_Int,      C4GM_HCenter },
	{ "MSG_VCenter"               ,C4V_Int,      C4GM_VCenter },
	{ "MSG_DropSpeech"            ,C4V_Int,      C4GM_DropSpeech },
	{ "MSG_WidthRel"              ,C4V_Int,      C4GM_WidthRel },
	{ "MSG_XRel"                  ,C4V_Int,      C4GM_XRel },
	{ "MSG_YRel"                  ,C4V_Int,      C4GM_YRel },
	{ "MSG_Zoom"                  ,C4V_Int,      C4GM_Zoom },

	{ "C4PT_User"                 ,C4V_Int,      C4PT_User },
	{ "C4PT_Script"               ,C4V_Int,      C4PT_Script },

	{ "CSPF_FixedAttributes"      ,C4V_Int,      CSPF_FixedAttributes },
	{ "CSPF_NoScenarioInit"       ,C4V_Int,      CSPF_NoScenarioInit },
	{ "CSPF_NoEliminationCheck"   ,C4V_Int,      CSPF_NoEliminationCheck },
	{ "CSPF_Invisible"            ,C4V_Int,      CSPF_Invisible },
	{ "CSPF_NoScenarioSave"       ,C4V_Int,      CSPF_NoScenarioSave },

	{ "DMQ_Sky"                   ,C4V_Int,      DMQ_Sky },
	{ "DMQ_Sub"                   ,C4V_Int,      DMQ_Sub },
	{ "DMQ_Bridge"                ,C4V_Int,      DMQ_Bridge },

	{ "PLRZOOM_Direct"            ,C4V_Int,      PLRZOOM_Direct },
	{ "PLRZOOM_NoIncrease"        ,C4V_Int,      PLRZOOM_NoIncrease },
	{ "PLRZOOM_NoDecrease"        ,C4V_Int,      PLRZOOM_NoDecrease },
	{ "PLRZOOM_LimitMin"          ,C4V_Int,      PLRZOOM_LimitMin },
	{ "PLRZOOM_LimitMax"          ,C4V_Int,      PLRZOOM_LimitMax },
	{ "PLRZOOM_Set"               ,C4V_Int,      PLRZOOM_Set },

	{ "ATTACH_Front"              ,C4V_Int,      C4ATTACH_Front },
	{ "ATTACH_Back"               ,C4V_Int,      C4ATTACH_Back },
	{ "ATTACH_MoveRelative"       ,C4V_Int,      C4ATTACH_MoveRelative },

	// sound modifier type
	{ "C4SMT_Reverb"              ,C4V_Int,      C4SoundModifierList::C4SMT_Reverb },
	{ "C4SMT_Echo"                ,C4V_Int,      C4SoundModifierList::C4SMT_Echo },
	{ "C4SMT_Equalizer"           ,C4V_Int,      C4SoundModifierList::C4SMT_Equalizer },

	{ "GUI_SetTag"               ,C4V_Int,      C4ScriptGuiWindowActionID::SetTag },
	{ "GUI_Call"                 ,C4V_Int,      C4ScriptGuiWindowActionID::Call },
	{ "GUI_GridLayout"           ,C4V_Int,      C4ScriptGuiWindowStyleFlag::GridLayout },
	{ "GUI_TightGridLayout"      ,C4V_Int,      C4ScriptGuiWindowStyleFlag::TightGridLayout },
	{ "GUI_VerticalLayout"       ,C4V_Int,      C4ScriptGuiWindowStyleFlag::VerticalLayout },
	{ "GUI_TextVCenter"          ,C4V_Int,      C4ScriptGuiWindowStyleFlag::TextVCenter },
	{ "GUI_TextHCenter"          ,C4V_Int,      C4ScriptGuiWindowStyleFlag::TextHCenter },
	{ "GUI_TextRight"            ,C4V_Int,      C4ScriptGuiWindowStyleFlag::TextRight },
	{ "GUI_TextBottom"           ,C4V_Int,      C4ScriptGuiWindowStyleFlag::TextBottom },
	{ "GUI_TextTop"              ,C4V_Int,      C4ScriptGuiWindowStyleFlag::None }, // note that top and left are considered default
	{ "GUI_TextLeft"             ,C4V_Int,      C4ScriptGuiWindowStyleFlag::None }, // they are only included for completeness
	{ "GUI_FitChildren"          ,C4V_Int,      C4ScriptGuiWindowStyleFlag::FitChildren },
	{ "GUI_Multiple"             ,C4V_Int,      C4ScriptGuiWindowStyleFlag::Multiple },
	{ "GUI_IgnoreMouse"          ,C4V_Int,      C4ScriptGuiWindowStyleFlag::IgnoreMouse },
	{ "GUI_NoCrop"               ,C4V_Int,      C4ScriptGuiWindowStyleFlag::NoCrop },

	// control states
	{ "CONS_Down"                ,C4V_Int,      C4PlayerControl::CONS_Down },
	{ "CONS_Up"                  ,C4V_Int,      C4PlayerControl::CONS_Up },
	{ "CONS_Moved"               ,C4V_Int,      C4PlayerControl::CONS_Moved },

	{ "PLRCON_MaxStrength"       ,C4V_Int,      C4GamePadControl::MaxStrength },

	{ nullptr, C4V_Nil, 0}
};

C4ScriptFnDef C4ScriptGameFnMap[]=
{
	{ "GameCallEx",    true, C4V_Any,    { C4V_String  ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any    ,C4V_Any    ,C4V_Any    ,C4V_Any}, FnGameCallEx    },
	{ "PlayerMessage", true, C4V_Int,    { C4V_Int     ,C4V_String  ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any    ,C4V_Any    ,C4V_Any    ,C4V_Any}, FnPlayerMessage },
	{ "Message",       true, C4V_Bool,   { C4V_String  ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any    ,C4V_Any    ,C4V_Any    ,C4V_Any}, FnMessage       },
	{ "AddMessage",    true, C4V_Bool,   { C4V_String  ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any    ,C4V_Any    ,C4V_Any    ,C4V_Any}, FnAddMessage    },
	{ "PV_KeyFrames",  true, C4V_Array,  { C4V_Int     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any     ,C4V_Any    ,C4V_Any    ,C4V_Any    ,C4V_Any}, FnPV_KeyFrames  },

	{ nullptr,            false, C4V_Nil,    { C4V_Nil     ,C4V_Nil     ,C4V_Nil     ,C4V_Nil     ,C4V_Nil     ,C4V_Nil     ,C4V_Nil    ,C4V_Nil    ,C4V_Nil    ,C4V_Nil}, nullptr               }
};
