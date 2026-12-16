// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4Simulation.h"

#include "c4group/C4Components.h"
#include "c4group/C4Group.h"
#include "game/C4GameScript.h"
#include "lib/C4Stat.h"
#include "lib/StdAdaptors.h"
#include "landscape/C4Scenario.h"
#include "object/C4Def.h"
#include "object/C4Object.h"
#include "player/C4Player.h"
#include "script/C4Effect.h"
#include "script/C4ScriptHost.h"

#include <set>

C4Simulation::C4Simulation(C4GameParameters &parameters, C4PlayerHost &host, C4Scenario &scenario,
	             C4AulScriptEngine &scripts,
	             C4GameObjects::Lifecycle lifecycle)
	: Scenario(scenario), Scripts(scripts), MaterialMap(scripts, &PXS), Landscape({MaterialMap, TextureMap, MassMover, PXS, scenario.Game.Realism, scenario.Landscape, RandomStream, Trace}),
	  Objects(Landscape, MaterialMap, PXS, Clock, scripts, Definitions, std::move(lifecycle)),
	  Players({Objects, Definitions, Landscape, scenario, Clock}, parameters, host)
{
}

// In-process snapshot. Object and script records use the same named fields
// and shared value table as Game.txt. No host, renderer or stream recorder
// is copied into the destination.
struct C4Simulation::Checkpoint
{
	C4SimulationClock clock;
	C4Weather weather;
	C4RandomStream random;
	C4MassMoverSet movers;
	C4PXSSystem particles;
	C4Landscape::Snapshot terrain;
	int index, objectCount;
	bool resort;
	std::string records;
	std::vector<std::string> inactive;
	std::set<C4ID> definitions;
	struct Texture { int index; std::string material, texture; int materialIndex; };
	std::vector<Texture> textures;
	std::vector<std::pair<int, std::string>> players;
};

namespace
{
// Keep legacy callbacks bound to the same world during a tick and while
// serializing or rebuilding objects. Nested operations restore their caller.
struct SimulationScope
{
	decltype(std::declval<C4AulScriptEngine &>().Activate()) scripts;
	decltype(std::declval<C4MaterialMap &>().Activate()) materials;
	decltype(std::declval<C4TextureMap &>().Activate()) textures;
	decltype(std::declval<C4Landscape &>().Activate()) landscape;
	C4RandomScope random;

	explicit SimulationScope(C4Simulation &sim)
		: scripts(sim.Scripts.Activate()), materials(sim.MaterialMap.Activate()),
		  textures(sim.TextureMap.Activate()), landscape(sim.Landscape.Activate()), random(sim.RandomStream) {}
};

// Resolve includes and appends without invoking game-only Definition callbacks.
struct LocalDefinitions final : C4ScriptDefinitions
{
	explicit LocalDefinitions(C4DefList &defs) : defs(defs) {}
	C4DefList &defs;
	bool needsGame = false;

	C4Def *GetByName(const std::string &name) override { return defs.GetByName(name); }
	C4Def *GetDef(int32_t index) override { return defs.GetDef(index); }
	int32_t GetDefCount() override { return defs.GetDefCount(); }
	void SortByPriority() override { defs.SortByPriority(); }
	void ResetIncludeDependencies() override { defs.ResetIncludeDependencies(); }
	void CallEveryDefinition() override
	{
		for (auto *def : defs.GetAllDefs())
			if (def->GetFunc("Definition")) needsGame = true;
	}
};

struct RuntimeRecords
{
	C4Simulation &sim;
	C4ValueNumbers &numbers;
	void CompileFunc(StdCompiler *compiler)
	{
		compiler->Value(mkParAdapt(sim.Objects, false, &numbers));
		compiler->Value(mkNamingAdapt(mkParAdapt(sim.Scripts, false, &numbers), "Script"));
	}
};
}

bool C4Simulation::LoadScenario(const char *scenarioPath, const char *materialPath, uint32_t seed,
                                const Checkpoint *resume)
{
	if (Landscape.GetWidth() || MaterialMap.Num || Definitions.GetDefCount() ||
	    Scripts.GameScript.ScenPropList.getPropList() || Players.GetCount()) return false;
	SimulationScope scope(*this);
	RandomStream.Seed(seed);
	C4Group scenario, materials;
	if (!scenario.Open(scenarioPath) || !materials.Open(materialPath) ||
	    !Scenario.Load(scenario, false, true) || Scenario.Head.SaveGame || Scenario.Landscape.ExactLandscape)
		return false;

	if (!Scenario.Definitions.SkipDefs.IsClear() || !Scenario.Game.Realism.ValueOverloads.IsClear()) return false;
	if (!Scenario.Head.NoInitialize &&
	    (!Scenario.Game.Goals.IsClear() || !Scenario.Game.Rules.IsClear() || !Scenario.Environment.Objects.IsClear() ||
	     !Scenario.Animals.FreeLife.IsClear() || !Scenario.Animals.EarthNest.IsClear() ||
	     !Scenario.Landscape.Vegetation.IsClear() || !Scenario.Landscape.InEarth.IsClear())) return false;

	// Never silently substitute generated terrain for a supplied map or saved world.
	for (const char *entry : {C4CFN_Map, C4CFN_MapFg, C4CFN_MapBg, C4CFN_DynLandscape,
	                          C4CFN_Landscape, C4CFN_LandscapeFg, C4CFN_LandscapeBg, C4CFN_Game,
	                          C4CFN_Material, C4CFN_System, C4CFN_ScenarioObjects, C4CFN_ScriptFiles})
		if (scenario.FindEntry(entry)) return false;
	for (const std::string_view module : Scenario.Definitions.GetModulesAsList())
		if (!module.empty() && module != C4CFN_Objects) return false;

	if (!TextureMap.LoadMap(materials, C4CFN_TexMap, nullptr, nullptr) || MaterialMap.Load(materials) <= 0)
		return false;
	// Texture names participate in material selection even without graphics.
	std::string name;
	for (const char *pattern : {"*.png", "*.jpg", "*.jpeg"})
	{
		materials.ResetSearch();
		while (materials.FindNextEntry(pattern, &name))
		{
			name.resize(name.rfind('.'));
			if (!TextureMap.GetTexture(name.c_str()) && !TextureMap.AddTexture(name.c_str(), nullptr)) return false;
		}
	}
	if (TextureMap.Init() || !MaterialMap.CrossMapMaterials(TextureMap, Scenario.Landscape.Material.c_str()))
		return false;

	InitCoreFunctionMap(&Scripts, &RandomStream);
	InitGameFunctionMap(*this);
	scenario.ResetSearch();
	while (scenario.FindNextEntry(C4CFN_DefFiles, &name))
	{
		C4Group group;
		auto def = std::make_unique<C4Def>(Scripts);
		if (!group.OpenAsChild(&scenario, name.c_str()) || group.FindEntry(C4CFN_DefFiles) || group.FindEntry(C4CFN_System) ||
		    !def->LoadDefCore(group) || def->id == C4ID::None || !Definitions.Add(def.get(), false)) return false;
		auto *loaded = def.release();
		loaded->RegisterId(Scripts, C4StringTable::Active());
		loaded->Script.Reg2List(&Scripts);
		if (group.FindEntry("Script.c"))
		{
			auto source = group.LoadEntryString("Script.c");
			if (!source || !loaded->Script.LoadData(name.c_str(), source->c_str(), nullptr)) return false;
		}
	}
	Definitions.BuildTable();
	if (!Scripts.GameScript.LoadData(scenarioPath, "", nullptr)) return false;
	LocalDefinitions local(Definitions);
	Scripts.Link(&local);
	if (Scripts.errCnt || local.needsGame) return false;
	if (resume) return RestoreCheckpoint(*resume);
	if (!Landscape.InitGenerated(1)) return false;
	RandomStream.Seed(seed);
	Landscape.ScenarioInit();
	Objects.Init();
	Weather.Init(Scenario.Weather, RandomStream);
	return true;
}

std::shared_ptr<const C4Simulation::Checkpoint> C4Simulation::SaveCheckpoint()
{
	if (!Landscape.GetWidth() || !Scripts.GameScript.ScenPropList.getPropList()) return {};
	// Deleted objects awaiting the removal sweep have no savegame record.
	for (auto *obj : Objects) if (!obj->Status) return {};
	SimulationScope scope(*this);
	auto state = std::make_shared<Checkpoint>();
	state->clock = Clock;
	state->weather = Weather;
	state->random.CopyStateFrom(RandomStream);
	state->movers = MassMover;
	state->particles = PXS;
	state->terrain = Landscape.Capture();
	for (auto *list : Objects.AllLists())
		for (auto *obj : *list)
		{
			if (!obj->GetGraphics() || !obj->GetGraphics()->pDef) return {};
			state->definitions.insert(obj->id);
			state->definitions.insert(obj->GetGraphics()->pDef->id);
		}
	for (int i = 1; i < C4M_MaxTexIndex; ++i)
	{
		auto *entry = TextureMap.GetEntry(i);
		if (!entry->isNull())
			state->textures.push_back({i, entry->GetMaterialName(), entry->GetTextureName(), entry->GetMaterialIndex()});
	}
	state->index = Scripts.NumberedPropLists.GetEnumerationIndex();
	state->objectCount = Objects.ObjectCount();
	state->resort = Objects.ResortPending;
	C4ValueNumbers numbers(Scripts.NumberedPropLists);
	for (auto *obj : Objects.InactiveObjects)
		state->inactive.emplace_back(DecompileToBuf<StdCompilerINIWrite>(
			mkNamingAdapt(mkParAdapt(*obj, &numbers), "Inactive")));
	// Register player references before writing the shared values section.
	for (auto *player = Players.First; player; player = player->Next)
		state->players.emplace_back(player->ID, DecompileToBuf<StdCompilerINIWrite>(
			mkNamingAdapt(mkParAdapt(*player, &numbers), "Player")));
	RuntimeRecords records{*this, numbers};
	state->records = DecompileToBuf<StdCompilerINIWrite>(records);
	return state;
}

bool C4Simulation::RestoreCheckpoint(const Checkpoint &state)
{
	if (Landscape.GetWidth() || Objects.First || Objects.InactiveObjects.First ||
	    Scripts.pGlobalEffects || Scripts.GameScript.pScenarioEffects ||
	    !Scripts.GameScript.ScenPropList.getPropList() ||
	    state.players.size() != static_cast<size_t>(Players.GetCount())) return false;
	for (auto id : state.definitions)
		if (!Definitions.ID2Def(id)) return false;
	for (const auto &slot : state.textures)
	{
		auto *entry = TextureMap.GetEntry(slot.index);
		if (entry->isNull() || slot.material != entry->GetMaterialName() ||
		    slot.texture != entry->GetTextureName() || slot.materialIndex != entry->GetMaterialIndex()) return false;
	}
	for (const auto &entry : state.players)
		if (!Players.GetByInfoID(entry.first)) return false;

	SimulationScope scope(*this);
	if (!Landscape.Restore(state.terrain)) return false;
	Objects.Init();
	Clock = state.clock;
	Weather = state.weather;
	MassMover = state.movers;
	PXS = state.particles;
	Objects.ResortPending = state.resort;
	Scripts.NumberedPropLists.SetEnumerationIndex(state.index);
	C4ValueNumbers numbers(Scripts.NumberedPropLists);
	RuntimeRecords records{*this, numbers};
	CompileFromBuf<StdCompilerINIRead>(records, state.records);
	if (Objects.ObjectCount() != state.objectCount) return false;
	for (const auto &data : state.inactive)
	{
		auto obj = std::make_unique<C4Object>(Objects);
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(mkParAdapt(*obj, &numbers), "Inactive"), data);
		if (obj->Status != C4OS_INACTIVE || !Objects.InactiveObjects.Add(obj.get(), C4ObjectList::stNone)) return false;
		obj.release();
	}
	Scripts.Denumerate(&numbers);
	numbers.Denumerate();
	Objects.PostLoad(false, &numbers);
	for (const auto &[id, data] : state.players)
	{
		auto *player = Players.GetByInfoID(id);
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(mkParAdapt(*player, &numbers), "Player"), data);
		player->DenumeratePointers();
	}
	RandomStream.CopyStateFrom(state.random);
	return true;
}

void C4Simulation::Step(const C4SWeather &weather, const Hooks &hooks)
{
	SimulationScope scope(*this);
	if (hooks.recordBlock) hooks.recordBlock("Ticks");
	Clock.Advance();
	if (hooks.frameStarted) hooks.frameStarted();

	// Keep the order and six-byte block names compatible with existing DebugRec files.
	C4ST_STARTNEW(objects, "C4Game::Execute ExecObjects")
	ExecuteObjects(hooks);
	C4ST_STOP(objects)

	if (hooks.recordBlock) hooks.recordBlock("GEEx\0");
	C4ST_STARTNEW(effects, "C4Game::Execute pGlobalEffects->Execute")
	C4Effect::Execute(&Scripts.pGlobalEffects);
	C4Effect::Execute(&Scripts.GameScript.pScenarioEffects);
	C4ST_STOP(effects)

	if (hooks.recordBlock) hooks.recordBlock("PXSEx");
	C4ST_STARTNEW(pxs, "C4Game::Execute PXS.Execute")
	PXS.Execute(Landscape, MaterialMap, Weather);
	C4ST_STOP(pxs)

	if (hooks.recordBlock) hooks.recordBlock("MMvEx");
	C4ST_STARTNEW(movers, "C4Game::Execute MassMover.Execute")
	MassMover.Execute(Landscape, MaterialMap);
	C4ST_STOP(movers)

	if (hooks.recordBlock) hooks.recordBlock("WtrEx");
	C4ST_STARTNEW(weatherStat, "C4Game::Execute Weather.Execute")
	if (Weather.Execute(Clock, weather, RandomStream) && hooks.seasonChanged)
		hooks.seasonChanged(Weather);
	C4ST_STOP(weatherStat)

	if (hooks.recordBlock) hooks.recordBlock("LdsEx");
	C4ST_STARTNEW(landscape, "C4Game::Execute Landscape.Execute")
	Landscape.Execute(Clock, Weather);
	C4ST_STOP(landscape)

	if (hooks.recordBlock) hooks.recordBlock("PlrEx");
	C4ST_STARTNEW(players, "C4Game::Execute Players.Execute")
	Players.Execute();
	C4ST_STOP(players)
}

void C4Simulation::ExecuteObjects(const Hooks &hooks)
{
	if (hooks.recordBlock) hooks.recordBlock("ObjEx");

	// Reverse traversal is part of the synchronized execution order.
	for (C4Object *obj : Objects.reverse())
	{
		if (!obj) continue;
		if (obj->Status)
			obj->Execute();
		else if (obj->RemovalDelay > 0)
			--obj->RemovalDelay;
	}

	if (hooks.recordBlock) hooks.recordBlock("ObjCC");

	// Cross check objects
	Objects.CrossCheck(!Clock.iTick3);

	if (hooks.recordBlock) hooks.recordBlock("ObjRs");

	// Resort
	if (Objects.ResortPending)
	{
		Objects.ResortPending = false;
		Objects.ResortUnsorted();
	}

	if (hooks.recordBlock) hooks.recordBlock("ObjRm");

	// Removal
	if (!Clock.iTick255)
	{
		Objects.RemoveDeletedObjects();
	}
}
