// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4Simulation.h"
#include "game/C4SimulationScope.h"
#include "game/C4StateDigest.h"
#include "control/C4GameParameters.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "game/C4GameScript.h"
#include "graphics/CSurface8.h"
#include "landscape/C4TransferZone.h"
#include "object/C4Command.h"
#include "object/C4Def.h"
#include "object/C4MeshAnimation.h"
#include "object/C4Object.h"
#include "player/C4Player.h"
#include "lib/StdAdaptors.h"
#include "lib/StdCompiler.h"
#include "script/C4Effect.h"
#include "script/C4ScriptHost.h"
#include "script/C4AulExec.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace
{
TEST(ScenarioHeader, MissingOriginKeepsParentFolderLookup)
{
	C4SHead head{};
	auto read = [&](const std::string &ini)
	{
		CompileFromBuf<StdCompilerINIRead>(mkNamingAdapt(mkParAdapt(head, false), "Head"), ini);
	};
	read("[Head]\nOrigin=../Test.ocs\n");
	EXPECT_EQ(std::string::npos, head.Origin.find(".."));
	EXPECT_FALSE(head.Origin.empty());
	read("[Head]\nTitle=Tutorial01\n");
	EXPECT_TRUE(head.Origin.empty());
}

// The simulation has no local input, renderer, sound or network session.
struct Host final : C4PlayerHost, C4ObjectPresentation
{
	C4PlayerControlDefs controls;
	std::vector<std::string> events;
	std::unique_ptr<C4MainMenu> CreateMenu() override { return nullptr; }
	C4PlayerControlDefs &ControlDefs() override { return controls; }
	C4Network2Stats *Statistics() const override { return nullptr; }
	void SetSoundModifier(int number, C4PropList *modifier) override
	{
		EXPECT_EQ(0, number);
		EXPECT_EQ(nullptr, modifier);
		events.emplace_back("sound");
	}
	void LogJoinFailure(JoinFailure reason, int max_players) override
	{
		EXPECT_EQ(JoinFailure::Full, reason);
		EXPECT_EQ(1, max_players);
		events.emplace_back("full");
	}
	void LogJoin(const char *name, bool scenario_init) override
	{
		EXPECT_TRUE(scenario_init);
		events.emplace_back(name);
	}
	void Pause() override { ADD_FAILURE(); }
	void PlayerJoinFinished() override { ADD_FAILURE(); }
	int StartupPlayerCount() const override { ADD_FAILURE(); return 0; }
	int GameTime() const override { return 12; }
	void EvaluatePlayer(C4Player &player) override
	{
		EXPECT_EQ(14, player.CurrentScore);
		events.emplace_back("evaluate");
	}
	void PlayerUnlinked(int id) override { EXPECT_EQ(1, id); events.emplace_back("unlink"); }
	void CloseViewports(int number, bool no_calls) override
	{
		EXPECT_EQ(0, number);
		EXPECT_TRUE(no_calls);
		events.emplace_back("close");
	}
	void RefreshMenus() override { events.emplace_back("refresh"); }
	bool NetworkEnabled() const override { ADD_FAILURE(); return false; }
	bool IsControlReplay() const override { ADD_FAILURE(); return false; }
	int added = 0, removed = 0;
	void ObjectAdded(C4ObjectList &, C4ObjectLink &) override { ++added; }
	void ObjectRemoved(C4ObjectList &, C4ObjectLink &) override { ++removed; }
	int entries = 0, exits = 0;
	void ContainerChanged(C4Object &item, C4Object *previous, C4Object *current) override
	{
		EXPECT_EQ(current, item.Contained);
		if (previous) ++exits;
		if (current) ++entries;
	}
	void InitAudibility(C4Object &) override {}
	void ReleaseParticles(C4Object &) override { ADD_FAILURE(); }
	std::vector<bool> splashes;
	std::vector<std::pair<int, int>> bubbles;
	std::vector<bool> actionSounds;
	void ActionSound(C4Object &, const char *, bool start) override { actionSounds.push_back(start); }
	void PlaySplash(C4Object &, bool large) override { splashes.push_back(large); }
	void ShowBirthday(C4Object &, int) override { ADD_FAILURE(); }
	void ClearMessages(C4Object &) override {}
	bool expectLightChanges = false;
	void UpdateLight(C4Object &) override { EXPECT_TRUE(expectLightChanges); }
	void RemoveLight(C4Object &) override { EXPECT_TRUE(expectLightChanges); }
};

struct ScriptDiagnostics final : C4AulErrorHandler
{
	std::vector<std::string> *expectedErrors = nullptr;
	void OnError(const char *msg) override
	{
		if (expectedErrors) expectedErrors->emplace_back(msg);
		else ADD_FAILURE() << msg;
	}
	void OnWarning(const char *msg) override { ADD_FAILURE() << msg; }
};

struct World
{
	ScriptDiagnostics diagnostics;
	World() { scripts.RegisterErrorHandler(&diagnostics); }

	C4AulScriptEngine scripts;
	C4Def definition{scripts};
	C4Def passenger{scripts};
	C4GameParameters parameters;
	C4Scenario scenario;
	Host host;
	C4TransferZones zones;
	C4Simulation simulation{parameters, host, scenario, scripts, {host, zones, [this](C4Object *obj)
	{
		scripts.AulExec.ClearPointers(obj);
		simulation.Players.ClearPointers(obj);
		simulation.Objects.ClearObjectReferences(obj);
	}, [this](int x, int y) { host.bubbles.emplace_back(x, y); }}};

	void JoinBot()
	{
		parameters.MaxPlayers = 1;
		auto packet = std::make_unique<C4ClientPlayerInfos>();
		auto info = std::make_unique<C4PlayerInfo>();
		ASSERT_TRUE(info->SetAsScriptPlayer("StepBot", 0x112233,
			C4PlayerInfo::PIF_NoScenarioInit | C4PlayerInfo::PIF_NoEliminationCheck, C4ID::None));
		info->SetID(1);
		packet->AddInfo(std::move(info));
		parameters.PlayerInfos.MergeInfo(std::move(packet));
		ASSERT_NE(nullptr, simulation.Players.Join(nullptr, true, 0, nullptr, parameters.PlayerInfos.GetPlayerInfoByID(1), nullptr));
	}

	void AddFallingObject(C4Object *&falling)
	{
		auto &sim = simulation;
		auto &def = definition;
		def.Category = C4D_Object;
		def.SetProperty(P_Plane, C4VInt(1));
		def.Shape.Set(-1, -1, 3, 3);
		ASSERT_TRUE(def.Shape.AddVertex(-1, 1));
		ASSERT_TRUE(def.Shape.AddVertex(1, 1));
		def.Shape.SetVertexCNAT(0, CNAT_Bottom);
		def.Shape.SetVertexCNAT(1, CNAT_Bottom);
		auto obj = std::make_unique<C4Object>(sim.Objects);
		ASSERT_TRUE(obj->Init(sim.Players, &def, nullptr, NO_OWNER, nullptr, 40, 20, 0, Fix0, itofix(1), Fix0, NO_OWNER));
		ASSERT_TRUE(sim.Objects.Add(obj.get()));
		falling = obj.release();
		falling->DoCon(FullCon, true);
	}

	~World()
	{
		simulation.Objects.DeleteObjects(true);
		simulation.Players.Clear();
		scripts.GameScript.Clear();
		scripts.Clear();
	}
};
}

TEST(SimulationStep, CrewDeathUsesOwnWorld)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	auto world = std::make_unique<World>();
	auto &sim = world->simulation;
	SimulationScope scope(sim);
	world->host.expectLightChanges = true;
	ASSERT_NO_FATAL_FAILURE(world->JoinBot());
	const auto planet = std::filesystem::path(OC_TEST_PLANET);
	ASSERT_TRUE(sim.LoadScenario((planet / "Tests.ocf/Minimal.ocs").string().c_str(),
	                             (planet / "Material.ocg").string().c_str(), 42));
	auto &def = world->definition;
	def.Category = C4D_Living;
	def.CrewMember = true;
	def.SetProperty(P_Plane, C4VInt(1));
	def.Shape.Set(-1, -1, 3, 3);
	auto *member = sim.NewObject(&def, nullptr, 0, nullptr, 30, 30, 0, Fix0, Fix0, Fix0, FullCon, 0, false);
	ASSERT_NE(nullptr, member);
	auto *player = sim.Players.Get(0);
	ASSERT_NE(nullptr, player);
	ASSERT_TRUE(player->SetObjectCrewStatus(member, true));
	EXPECT_TRUE(member->IsPlayerObject());
	EXPECT_FALSE(member->IsUserPlayerObject());
	member->AssignDeath(true);
	EXPECT_FALSE(member->GetAlive());
	EXPECT_FALSE(member->IsPlayerObject());
	EXPECT_EQ(0, player->Crew.ObjectCount());
}

TEST(SimulationStep, LoadScenarioWithoutApplication)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	const auto planet = std::filesystem::path(OC_TEST_PLANET);
	const auto materials = (planet / "Material.ocg").string();
	auto load = [&](World &world, const char *name, uint32_t seed, const C4Simulation::Checkpoint *resume = nullptr)
	{
		auto path = (planet / "Tests.ocf" / name).string();
		return world.simulation.LoadScenario(path.c_str(), materials.c_str(), seed, resume);
	};
	auto original = std::make_unique<World>();
	ASSERT_TRUE(load(*original, "Minimal.ocs", 42));
	auto &sim = original->simulation;
	EXPECT_EQ(800, sim.Landscape.GetWidth());
	EXPECT_EQ(400, sim.Landscape.GetHeight());
	ASSERT_NE(MNone, sim.MaterialMap.System.earth);
	EXPECT_GT(sim.Landscape.GetMatCount(sim.MaterialMap.System.earth), 0);
	EXPECT_FALSE(load(*original, "Minimal.ocs", 42));
	auto copy = std::make_unique<World>();
	ASSERT_TRUE(load(*copy, "Minimal.ocs", 42));
	EXPECT_EQ(StateDigest(sim), StateDigest(copy->simulation));
	copy = std::make_unique<World>();
	ASSERT_TRUE(load(*copy, "Minimal.ocs", 43));
	EXPECT_NE(sim.Landscape.Capture().foreground, copy->simulation.Landscape.Capture().foreground);
	copy.reset();
	for (int i = 0; i < 10; ++i) sim.Step(original->scenario.Weather, {});
	auto checkpoint = sim.SaveCheckpoint();
	ASSERT_TRUE(checkpoint);
	copy = std::make_unique<World>();
	ASSERT_TRUE(load(*copy, "Minimal.ocs", 7, checkpoint.get()));
	for (int i = 0; i < 20; ++i)
	{
		sim.Step(original->scenario.Weather, {});
		copy->simulation.Step(copy->scenario.Weather, {});
		EXPECT_EQ(StateDigest(sim), StateDigest(copy->simulation));
	}
	copy.reset();
	original.reset();
	auto local = std::make_unique<World>();
	ASSERT_TRUE(load(*local, "LocalDefsOnly.ocs", 11));
	auto *clonk = local->simulation.Definitions.ID2Def(C4ID(std::string("Clonk")));
	ASSERT_NE(nullptr, clonk);
	EXPECT_EQ(8, clonk->Shape.Wdt);
	local.reset();
	auto included = std::make_unique<World>();
	ASSERT_TRUE(load(*included, "IncludeTest.ocs", 11));
	auto *child = included->simulation.Definitions.ID2Def(C4ID(std::string("DummyChild")));
	ASSERT_NE(nullptr, child);
	EXPECT_NE(nullptr, child->GetPropertyPropList(P_ActMap));
	included.reset();
	EXPECT_FALSE(load(*std::make_unique<World>(), "Random.ocs", 11));
	EXPECT_FALSE(load(*std::make_unique<World>(), "Missing.ocs", 11));
	EXPECT_FALSE(C4Game::HasActive());
	EXPECT_FALSE(C4Application::HasInstance());
}

namespace
{
namespace fs = std::filesystem;
struct ScenarioFiles
{
	const fs::path path = fs::temp_directory_path() /
		("oc-simulation-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".ocs");
	const fs::path local = path / "Local.ocd" / "Probe.ocd";
	ScenarioFiles()
	{
		if (!fs::create_directory(path)) throw std::runtime_error("Temporary scenario already exists");
		fs::create_directories(local);
	}
	~ScenarioFiles() { std::error_code ec; fs::remove_all(path, ec); }

	bool Load(World &w, const C4Simulation::Checkpoint *resume = nullptr) const
	{
		const auto planet = fs::path(OC_TEST_PLANET);
		const auto materials = (planet / "Material.ocg").string();
		return w.simulation.LoadScenario(path.string().c_str(), materials.c_str(), 42, resume);
	}
};
}

TEST(SimulationStep, ScenarioCreatesOwnedObjects)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	ScenarioFiles files;
	std::ofstream(files.path / "Scenario.txt") << R"([Head]
NoInitialize=true
[Definitions]
LocalOnly=1
)";
	std::ofstream(files.local / "DefCore.txt") << R"([DefCore]
id=Probe
Category=C4D_StaticBack
Width=8
Height=8
Offset=-4,-4
)";
	std::ofstream(files.local / "Script.c") << R"(
		local parent, child, phase, changes;
		func Construction(object creator)
		{
			if (GetCon() != 0) FatalError("Already complete");
			phase = 1;
			parent = creator;
			if (!creator) child = CreateObjectAbove(Probe, 10, 12);
		}
		func Initialize()
		{
			if (phase != 1 || GetCon() != 100) FatalError("Wrong construction order");
			phase = 2;
			changes = 0;
		}
		func OnOwnerChanged(int current, int old)
		{
			if (GetOwner() != current || GetController() != current || old == current) FatalError("Bad transfer");
			++changes;
		}
	)";
	std::ofstream(files.path / "Script.c") << R"(
		local root;
		func Initialize()
		{
			if (CreateObject(Probe, 10, 10, 99)) FatalError("Invalid owner accepted");
			root = CreateObject(Probe, 40, 30, 0);
		}
		func Root() { return root; }
		func Check()
		{
			return root.phase == 2 && root.child.phase == 2 && root.child.parent == root
			    && root->GetX() == 40 && root->GetY() == 30 && root.child->GetX() == 50 && root.child->GetY() == 38
			    && root->GetOwner() == 0 && root.child->GetOwner() == 0 && root.child->GetController() == 0;
		}
		func Transfer()
		{
			return !root.child->SetOwner(99) && root.child->SetOwner(NO_OWNER)
			    && root.child->SetOwner(NO_OWNER) && root.child.changes == 1;
		}
	)";
	auto first = std::make_unique<World>();
	ASSERT_NO_FATAL_FAILURE(first->JoinBot());
	ASSERT_TRUE(files.Load(*first));
	auto &sim = first->simulation;
	ASSERT_EQ(2, sim.Objects.ObjectCount());
	ASSERT_TRUE(first->scripts.GameScript.Call("Check", nullptr, true).getBool());
	auto *root = first->scripts.GameScript.Call("Root", nullptr, true).getObj();
	ASSERT_NE(nullptr, root);
	auto checkpoint = sim.SaveCheckpoint();
	ASSERT_TRUE(checkpoint);
	auto copy = std::make_unique<World>();
	ASSERT_NO_FATAL_FAILURE(copy->JoinBot());
	copy->host.expectLightChanges = true;
	ASSERT_TRUE(files.Load(*copy, checkpoint.get()));
	copy->host.expectLightChanges = false;
	EXPECT_TRUE(copy->scripts.GameScript.Call("Check", nullptr, true).getBool());
	EXPECT_NE(root, copy->scripts.GameScript.Call("Root", nullptr, true).getObj());
	for (auto *world : {first.get(), copy.get()})
	{
		auto scope = world->scripts.Activate();
		EXPECT_TRUE(world->scripts.GameScript.Call("Transfer", nullptr, true).getBool());
	}
	for (int i = 0; i < 20; ++i)
	{
		sim.Step(sim.Scenario.Weather, {});
		copy->simulation.Step(copy->scenario.Weather, {});
		EXPECT_EQ(StateDigest(sim), StateDigest(copy->simulation));
	}
	copy.reset();
	first.reset();
	std::ofstream(files.local / "Script.c") << "func Construction() { RemoveObject(); }";
	std::ofstream(files.path / "Script.c") << "func Initialize() { if (CreateObject(Probe)) FatalError(\"Deleted object returned\"); }";
	auto removed = std::make_unique<World>();
	ASSERT_TRUE(files.Load(*removed));
	EXPECT_FALSE(removed->simulation.SaveCheckpoint());
	for (int i = 0; i < 255; ++i) removed->simulation.Step(removed->scenario.Weather, {});
	EXPECT_EQ(nullptr, removed->simulation.Objects.First);
	EXPECT_TRUE(removed->simulation.SaveCheckpoint());
}

TEST(SimulationStep, ScenarioMovesAndResumesCommands)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	ScenarioFiles files;
	std::ofstream(files.path / "Scenario.txt") << R"([Head]
NoInitialize=true
[Definitions]
LocalOnly=1
)";
	std::ofstream(files.local / "DefCore.txt") << R"([DefCore]
id=Probe
Category=C4D_Object
Width=3
Height=3
Offset=-1,-1
Vertices=2
VertexX=-1,1
VertexY=1,1
VertexCNAT=8,8
VertexFriction=100,100
Mass=10
Pathfinder=1
)";
	std::ofstream(files.local / "Script.c") << R"(
		local ActMap = {
			Travel = { Prototype = Action, Name = "Travel", Procedure = DFA_FLOAT,
				Speed = 200, Accel = 50, Decel = 50, Length = 4, Delay = 2,
				StartCall = "Started", PhaseCall = "Advance", Sound = "Travel" }
		};
		local starts, phases, arrived, landed;
		func Started() { ++starts; }
		func Advance() { ++phases; }
		func Launch()
		{
			starts = phases = arrived = landed = 0;
			SetPosition(30, 20);
			if (!SetAction("Travel")) FatalError("Missing action");
			SetXDir(10);
			SetYDir(0);
			if (!SetCommand("MoveTo", nil, 110, 20, nil, C4CMD_MoveTo_NoPosAdjust)) FatalError("Move");
			if (!AppendCommand("Wait", nil, 4)) FatalError("Wait");
			if (!AppendCommand("Call", this, 42, 0, nil, 0, "Arrive")) FatalError("Call");
			if (AddCommand("Acquire")) FatalError("Unsupported command");
		}
		func Arrive(object sender, int value)
		{
			if (sender != this || value != 42 || Abs(GetX() - 110) > 10) FatalError("Bad arrival");
			++arrived;
			SetAction("Idle");
			SetXDir(0);
			SetYDir(20);
		}
		func Hit() { ++landed; }
	)";
	std::ofstream(files.path / "Script.c") << R"(
		local probe;
		func Initialize()
		{
			probe = CreateObject(Probe, 10, 10);
			probe->Launch();
		}
		func Travelling()
		{
			return probe->GetAction() == "Travel" && probe->GetProcedure() == DFA_FLOAT
			    && probe->GetCommand() == "MoveTo" && probe->GetCommand(0, 1) == "Wait"
			    && probe->GetCommand(1, 2) == probe && probe->GetX() > 30 && probe->GetXDir() > 0
			    && probe.starts == 1 && probe.phases > 0;
		}
		func Detour() { return !PathFree(20, 90, 120, 90) && GetPathLength(20, 90, 120, 90) > 100; }
		func Done()
		{
			return probe.arrived == 1 && probe.landed > 0 && !probe->GetCommand()
			    && probe->GetAction() == "Idle" && probe->GetY() == 58
			    && probe->GBackSolid(0, 2) && (probe->GetContact(-1, CNAT_Bottom) & CNAT_Bottom);
		}
	)";
	auto first = std::make_unique<World>();
	ASSERT_TRUE(files.Load(*first));
	auto &sim = first->simulation;
	const auto earth = MatTex2PixCol(sim.MaterialMap.Map[sim.MaterialMap.System.earth].DefaultMatTex);
	for (int x = 70; x < 150; ++x) ASSERT_TRUE(sim.Landscape.SetPix2(x, 60, earth, 0));
	for (int y = 75; y <= 105; ++y) ASSERT_TRUE(sim.Landscape.SetPix2(60, y, earth, 0));
	ASSERT_TRUE(first->scripts.GameScript.Call("Detour", nullptr, true).getBool());
	for (int i = 0; i < 10; ++i) sim.Step(sim.Scenario.Weather, {});
	ASSERT_TRUE(first->scripts.GameScript.Call("Travelling", nullptr, true).getBool());
	auto checkpoint = sim.SaveCheckpoint();
	ASSERT_TRUE(checkpoint);
	auto copy = std::make_unique<World>();
	copy->host.expectLightChanges = true;
	ASSERT_TRUE(files.Load(*copy, checkpoint.get()));
	ASSERT_TRUE(copy->scripts.GameScript.Call("Travelling", nullptr, true).getBool());
	EXPECT_TRUE(copy->scripts.GameScript.Call("Detour", nullptr, true).getBool());
	for (int i = 0; i < 90; ++i)
	{
		sim.Step(sim.Scenario.Weather, {});
		copy->simulation.Step(copy->scenario.Weather, {});
		ASSERT_EQ(StateDigest(sim), StateDigest(copy->simulation)) << i;
	}
	for (auto *world : {first.get(), copy.get()})
	{
		auto scope = world->scripts.Activate();
		EXPECT_TRUE(world->scripts.GameScript.Call("Done", nullptr, true).getBool());
	}
	EXPECT_EQ((std::vector<bool>{true, false}), first->host.actionSounds);
}

TEST(SimulationStep, ScenarioSearchesAndTransfersContents)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	ScenarioFiles files;
	std::ofstream(files.path / "Scenario.txt") << R"([Head]
NoInitialize=true
[Definitions]
LocalOnly=1
)";
	std::ofstream(files.local / "DefCore.txt") << R"([DefCore]
id=Probe
Category=C4D_StaticBack
Width=8
Height=8
Mass=10
Offset=-4,-4
)";
	std::ofstream(files.local / "Script.c") << R"(
		local events;
		func Initialize() { events = 0; }
		func RejectCollect(id type, object item) { return GetOwner() == 0; }
		func Collection2(object item) { events = 10 * events + 1; }
		func Entrance(object box) { events = 10 * events + 2; }
		func Ejection(object item) { events = 10 * events + 3; }
		func Departure(object box) { events = 10 * events + 4; }
		func Nearest()
		{
			return FindObject(Find_ID(Probe), Find_Exclude(this), Find_NoContainer(), Find_Distance(80), Sort_Distance());
		}
	)";
	std::ofstream(files.path / "Script.c") << R"(
		local box, other, item, moved;
		func Initialize()
		{
			box = CreateObject(Probe, 40, 30, 0);
			other = CreateObject(Probe, 90, 30);
			item = box->CreateContents(Probe);
			if (box->Enter(item) || item->Enter(item)) FatalError("Container cycle");
			AddEffect("Move", this, 1, 1, this);
		}
		func Check()
		{
			var list = FindObjects(Find_ID(Probe), Find_NoContainer(), Sort_Distance(100, 30));
			return GetLength(list) == 2 && list[0] == other && list[1] == box && box->Nearest() == other
			    && ObjectCount(Find_ID(Probe), Find_Owner(0)) == 2 && ObjectCount(Find_Team(0)) == 3
			    && FindObject(Find_Container(box)) == item && box->ContentsCount(Probe) == 1
			    && box->Contents(0) == item && box->FindContents(Probe) == item && item->Contained() == box
			    && item->GetID() == Probe && box->GetMass() == 20 && other->GetMass() == 10
			    && item.events == 2 && box.events == 1;
		}
		func FxMoveTimer(target, effect, int time)
		{
			if (time != 3) return FX_OK;
			moved = item->Exit() && !box->Collect(item, true) && other->Collect(item, true);
			return FX_Execute_Kill;
		}
		func Moved()
		{
			return moved && !box->ContentsCount() && other->Contents() == item && item->Contained() == other
			    && item->GetController() == NO_OWNER && item->GetOwner() == 0
			    && box->GetMass() == 10 && other->GetMass() == 20
			    && item.events == 242 && box.events == 13 && other.events == 1
			    && ObjectCount(Find_AnyContainer()) == 1 && FindObject(Find_Container(other)) == item;
		}
	)";
	auto first = std::make_unique<World>();
	ASSERT_NO_FATAL_FAILURE(first->JoinBot());
	ASSERT_TRUE(files.Load(*first));
	ASSERT_TRUE(first->scripts.GameScript.Call("Check", nullptr, true).getBool());
	EXPECT_EQ(1, first->host.entries);
	first->simulation.Step(first->scenario.Weather, {});
	auto checkpoint = first->simulation.SaveCheckpoint();
	ASSERT_TRUE(checkpoint);
	auto copy = std::make_unique<World>();
	ASSERT_NO_FATAL_FAILURE(copy->JoinBot());
	copy->host.expectLightChanges = true;
	ASSERT_TRUE(files.Load(*copy, checkpoint.get()));
	ASSERT_TRUE(copy->scripts.GameScript.Call("Check", nullptr, true).getBool());
	EXPECT_EQ(0, copy->host.entries);
	for (int i = 0; i < 20; ++i)
	{
		first->simulation.Step(first->scenario.Weather, {});
		copy->simulation.Step(copy->scenario.Weather, {});
		EXPECT_EQ(StateDigest(first->simulation), StateDigest(copy->simulation));
	}
	for (auto *world : {first.get(), copy.get()})
	{
		auto scope = world->scripts.Activate();
		EXPECT_TRUE(world->scripts.GameScript.Call("Moved", nullptr, true).getBool());
		EXPECT_EQ(1, world->host.exits);
	}
	EXPECT_EQ(2, first->host.entries);
	EXPECT_EQ(1, copy->host.entries);
}

TEST(SimulationStep, ScriptedScenarioWithSharedDefinitions)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	ScenarioFiles files;
	const auto &path = files.path, &local = files.local;
	std::ofstream(local / "DefCore.txt") << "[DefCore]\nid=Probe\nCategory=C4D_StaticBack\nWidth=8\nHeight=8\n";
	std::ofstream(local / "Script.c") << "func Definition(proplist def) { def.TestIcon = Icon_Arrow; }";
	std::ofstream(path / "Scenario.txt") << R"([Head]
NoInitialize=true
[Definitions]
Definition1=Objects.ocd/Icons.ocd
[Landscape]
MapWidth=100,0,64,10000
MapHeight=50,0,40,10000
)";
	std::ofstream(path / "Script.c") << R"(
		local total;
		func Initialize()
		{
			if (GetMaterialCount(Material("Earth"), true) <= 0) FatalError("Missing earth");
			total = LandscapeWidth() + LandscapeHeight();
			SetGravity(37);
			AddEffect("Count", this, 1, 1, this);
		}
		func FxCountTimer(target, effect, int time)
		{
			total += GetGravity() + Random(100);
			return FX_OK;
		}
		func Total() { return total; }
		func Arrow() { return Probe.TestIcon; }
	)";
	auto load = [&](World &w, const C4Simulation::Checkpoint *resume = nullptr) { return files.Load(w, resume); };
	auto total = [](World &w)
	{
		auto scope = w.scripts.Activate();
		return w.scripts.GameScript.Call("Total", nullptr, true).getInt();
	};
	auto first = std::make_unique<World>();
	ASSERT_TRUE(load(*first));
	EXPECT_EQ(1200, total(*first));
	auto *arrow = first->simulation.Definitions.GetByName("Icon_Arrow");
	ASSERT_NE(nullptr, arrow);
	EXPECT_NE(nullptr, first->simulation.Definitions.GetByName("Icon_Bubbles"));
	EXPECT_EQ(arrow, first->scripts.GameScript.Call("Arrow", nullptr, true).getPropList());
	for (int i = 0; i < 4; ++i) first->simulation.Step(first->scenario.Weather, {});
	EXPECT_GT(total(*first), 1200);
	auto checkpoint = first->simulation.SaveCheckpoint();
	ASSERT_TRUE(checkpoint);
	auto second = std::make_unique<World>();
	ASSERT_TRUE(load(*second, checkpoint.get()));
	EXPECT_NE(arrow, second->simulation.Definitions.GetByName("Icon_Arrow"));
	EXPECT_EQ(total(*first), total(*second));
	for (int i = 0; i < 20; ++i)
	{
		first->simulation.Step(first->scenario.Weather, {});
		second->simulation.Step(second->scenario.Weather, {});
		EXPECT_EQ(total(*first), total(*second));
		EXPECT_EQ(StateDigest(first->simulation), StateDigest(second->simulation));
	}
	second.reset();
	first.reset();
	auto reject = [&](const char *source)
	{
		std::ofstream(path / "Script.c") << source;
		std::vector<std::string> errors;
		auto world = std::make_unique<World>();
		world->diagnostics.expectedErrors = &errors;
		EXPECT_FALSE(load(*world));
		EXPECT_FALSE(errors.empty());
		EXPECT_EQ(&world->diagnostics, world->scripts.GetErrorHandler());
	};
	reject(R"(func Unused() { Music("test"); })");
	reject(R"(func Initialize() { FatalError("stop"); })");
	std::ofstream(path / "Scenario.txt") << "[Definitions]\nDefinition1=Missing.ocd\n";
	std::ofstream(path / "Script.c") << "func Initialize() {}";
	EXPECT_FALSE(load(*std::make_unique<World>()));
	std::ofstream(path / "Scenario.txt") << "[Definitions]\nLocalOnly=1\n";
	auto missing = std::make_unique<World>();
	missing->scripts.UnregisterErrorHandler(&missing->diagnostics);
	auto *handler = missing->scripts.GetErrorHandler();
	EXPECT_FALSE(load(*missing));
	EXPECT_EQ(handler, missing->scripts.GetErrorHandler());
	EXPECT_FALSE(C4Application::HasInstance());
}

TEST(SimulationStep, CheckpointContinuesWithoutApplication)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	struct Scene : World
	{
		void Prepare()
		{
			host.expectLightChanges = true;
			auto &sim = simulation;
			auto &materials = sim.MaterialMap;
			materials.Map = std::make_unique<C4Material[]>(1);
			materials.Num = 1;
			materials.Map[0].Name = "Rock";
			materials.Map[0].Density = C4M_Solid;
			materials.Map[0].KeepSinglePixels = true;
			ASSERT_TRUE(sim.TextureMap.AddTexture("Plain", nullptr));
			ASSERT_TRUE(sim.TextureMap.AddEntry(1, "Rock", "Plain"));
			ASSERT_EQ(0, sim.TextureMap.Init());
			InitCoreFunctionMap(&scripts, &sim.RandomStream);
			InitGameFunctionMap(sim);
			definition.id = C4ID(std::string("CheckpointItem"));
			definition.Category = C4D_Object;
			definition.SetProperty(P_Plane, C4VInt(1));
			definition.Shape.Set(-1, -1, 3, 3);
			ASSERT_TRUE(definition.Shape.AddVertex(0, 1));
			definition.Shape.SetVertexCNAT(0, CNAT_Bottom);
			passenger.id = C4ID(std::string("CheckpointGraphics"));
			passenger.RegisterId(scripts, C4StringTable::Active());
			sim.Definitions.table.emplace(passenger.id, &passenger);
			definition.RegisterId(scripts, C4StringTable::Active());
			sim.Definitions.table.emplace(definition.id, &definition);
			ASSERT_TRUE(scripts.GameScript.LoadData("Checkpoint", R"(
				local total, item, last_object_tick;
				func Start(object obj)
				{
					item = obj;
					total = 0;
					AddEffect("BeforeCount", obj, 1, 2, this);
					AddEffect("Count", this, 1, 2, this);
				}
				func FxBeforeCountTimer(object target, effect, int time)
				{
					last_object_tick = time;
					return FX_OK;
				}
				func FxCountTimer(target, effect, int time)
				{
					if (time != last_object_tick) return FX_Execute_Kill;
					total += time + Random(100) + FrameCounter();
					DoPlayerScore(0, 1);
					return FX_OK;
				}
				func Total() { return total; }
				func Item() { return item; }
			)", nullptr));
			scripts.Link(nullptr);
			ASSERT_EQ(0, scripts.errCnt);
			JoinBot();
		}

		void Start()
		{
			auto &sim = simulation;
			ASSERT_TRUE(sim.Landscape.InitEmpty(128, 96));
			sim.Landscape.SetGravity(itofix(1));
			for (int x = 20; x < 60; ++x) ASSERT_TRUE(sim.Landscape.SetPix2(x, 60, 1, 1));
			sim.Objects.Init();
			sim.RandomStream.Seed(101);
			sim.Weather.Wind = 7;
			sim.Clock.iTick35 = 9;
			auto obj = std::make_unique<C4Object>(sim.Objects);
			ASSERT_TRUE(obj->Init(sim.Players, &definition, nullptr, NO_OWNER, nullptr, 40, 20, 0, Fix0, itofix(1), Fix0, NO_OWNER));
			ASSERT_TRUE(sim.Objects.Add(obj.get()));
			auto *item = obj.release();
			item->DoCon(FullCon, true);
			ASSERT_TRUE(item->SetGraphics(nullptr, &passenger));
			auto inactive = std::make_unique<C4Object>(sim.Objects);
			ASSERT_TRUE(inactive->Init(sim.Players, &definition, nullptr, NO_OWNER, nullptr, 50, 20, 0, Fix0, Fix0, Fix0, NO_OWNER));
			ASSERT_TRUE(sim.Objects.Add(inactive.get()));
			sim.Objects.Deactivate(inactive.release(), false);
			item->Command = new C4Command();
			item->Command->Command = C4CMD_Wait;
			item->Command->cObj = item;
			item->Command->Target = item;
			item->Command->Target2 = sim.Objects.InactiveObjects.First->Obj;
			item->Command->Evaluated = true;
			item->Command->UpdateInterval = 17;
			scripts.GameScript.Call("Start", &C4AulParSet(item), true);
			for (int i = 0; i < 5; ++i) sim.Step(scenario.Weather, {});
		}

		auto Observe()
		{
			auto &sim = simulation;
			auto *item = sim.Objects.First->Obj;
			return std::make_tuple(StateDigest(sim), sim.Clock.FrameCounter, sim.Clock.iTick35, sim.Weather.Wind,
			                       item->Number, item->GetY(), item->ydir, item->Command ? item->Command->UpdateInterval : -1,
			                       sim.Players.Get(0)->CurrentScore, scripts.GameScript.Call("Total", nullptr, true).getInt(),
			                       sim.RandomStream.Count(), sim.RandomStream.Fingerprint(), sim.Landscape.GetMatCount(0));
		}
	};
	for (bool destroy_source : {true, false})
	{
		auto source = std::make_unique<Scene>();
		ASSERT_NO_FATAL_FAILURE(source->Prepare());
		ASSERT_NO_FATAL_FAILURE(source->Start());
		auto state = source->simulation.SaveCheckpoint();
		ASSERT_TRUE(state);
		auto copy = std::make_unique<Scene>();
		ASSERT_NO_FATAL_FAILURE(copy->Prepare());
		// Incompatible definitions must fail before changing the destination.
		copy->simulation.Definitions.table.erase(copy->passenger.id);
		ASSERT_FALSE(copy->simulation.RestoreCheckpoint(*state));
		EXPECT_EQ(0, copy->simulation.Landscape.GetWidth());
		copy->simulation.Definitions.table.emplace(copy->passenger.id, &copy->passenger);
		ASSERT_TRUE(copy->simulation.RestoreCheckpoint(*state));
		ASSERT_FALSE(copy->simulation.RestoreCheckpoint(*state));
		ASSERT_NE(nullptr, copy->simulation.Objects.First);
		auto *item = copy->simulation.Objects.First->Obj;
		EXPECT_EQ(&copy->definition, item->Def);
		EXPECT_EQ(&copy->passenger.Graphics, item->GetGraphics());
		EXPECT_EQ(item, copy->scripts.GameScript.Call("Item", nullptr, true).getObj());
		ASSERT_NE(nullptr, item->Command);
		EXPECT_EQ(item, item->Command->Target.Get());
		ASSERT_NE(nullptr, copy->simulation.Objects.InactiveObjects.First);
		EXPECT_EQ(copy->simulation.Objects.InactiveObjects.First->Obj, item->Command->Target2.Get());
		EXPECT_EQ(1, copy->simulation.Landscape.GetBackPix(40, 60));
		ASSERT_NE(nullptr, item->pEffects);
		EXPECT_EQ(5, item->pEffects->iTime);
		EXPECT_EQ(source->Observe(), copy->Observe());
		for (int i = 0; i < 40; ++i)
		{
			SCOPED_TRACE(i);
			source->simulation.Step(source->scenario.Weather, {});
			copy->simulation.Step(copy->scenario.Weather, {});
			ASSERT_EQ(source->Observe(), copy->Observe());
		}
		EXPECT_EQ(58, item->GetY());
		EXPECT_EQ(nullptr, item->Command);
		EXPECT_EQ(22, copy->simulation.Players.Get(0)->CurrentScore);
		auto &survivor = destroy_source ? copy : source;
		(destroy_source ? source : copy).reset();
		ASSERT_EQ(&survivor->scripts, &C4AulScriptEngine::Active());
		survivor->simulation.Step(survivor->scenario.Weather, {});
		EXPECT_EQ(23, survivor->simulation.Players.Get(0)->CurrentScore);
		survivor.reset();
		EXPECT_FALSE(C4AulScriptEngine::HasActive());
		auto replay = std::make_unique<Scene>();
		ASSERT_NO_FATAL_FAILURE(replay->Prepare());
		ASSERT_TRUE(replay->simulation.RestoreCheckpoint(*state));
		EXPECT_EQ(5, replay->simulation.Clock.FrameCounter);
		EXPECT_EQ(2, replay->simulation.Players.Get(0)->CurrentScore);
		EXPECT_EQ(replay->simulation.Objects.First->Obj, replay->scripts.GameScript.Call("Item", nullptr, true).getObj());
	}
	EXPECT_FALSE(C4AulScriptEngine::HasActive());
}

TEST(SimulationStep, RestoresNativeReferencesInTheDestinationWorld)
{
	ASSERT_FALSE(C4Game::HasActive());
	C4StringTable strings;
	struct Scene : World
	{
		std::vector<C4Object *> items;
		void Init(int count, int speed)
		{
			ASSERT_TRUE(simulation.Landscape.InitEmpty(128, 96));
			simulation.Objects.Init();
			definition.Category = C4D_Object;
			definition.SetProperty(P_Plane, C4VInt(1));
			for (int i = 0; i < count; ++i)
			{
				auto obj = std::make_unique<C4Object>(simulation.Objects);
				ASSERT_TRUE(obj->Init(simulation.Players, &definition, nullptr, NO_OWNER, nullptr,
				                      20 + i, 30, 0, itofix(speed), Fix0, Fix0, NO_OWNER));
				ASSERT_TRUE(simulation.Objects.Add(obj.get()));
				items.push_back(obj.release());
			}
		}
	};
	auto a = std::make_unique<Scene>();
	ASSERT_NO_FATAL_FAILURE(a->Init(3, 1));
	C4ValueNumbers source(a->scripts.NumberedPropLists);
	C4ObjectList order;
	for (int index : {1, 2, 0}) ASSERT_TRUE(order.Add(a->items[index], C4ObjectList::stNone));
	auto list_bytes = DecompileToBuf<StdCompilerBinWrite>(order);
	auto direct_bytes = DecompileToBuf<StdCompilerBinWrite>(C4ObjectPtr(a->items[1]));
	auto optional_bytes = DecompileToBuf<StdCompilerBinWrite>(C4ObjectRef(a->items[2]));
	C4ValueProviderX animation(a->items[0], Fix0, Fix0, itofix(10), 10);
	auto animation_bytes = DecompileToBuf<StdCompilerBinWrite>(animation);
	C4Command command;
	command.Command = C4CMD_Follow;
	command.Target = a->items[0];
	command.Target2 = a->items[1];
	command.Tx = C4VObj(a->items[1]);
	command.Data = C4VObj(a->items[0]);
	auto command_bytes = DecompileToBuf<StdCompilerBinWrite>(mkParAdapt(command, &source));

	// B reuses the first two numbers but has no object for the third.
	auto b = std::make_unique<Scene>();
	ASSERT_NO_FATAL_FAILURE(b->Init(2, 3));
	ASSERT_EQ(a->items[0]->Number, b->items[0]->Number);
	ASSERT_EQ(a->items[1]->Number, b->items[1]->Number);
	auto restore = [&](Scene &scene, int speed)
	{
		auto &objects = scene.simulation.Objects;
		C4ValueNumbers values(scene.scripts.NumberedPropLists);
		C4ObjectList restored;
		CompileFromBuf<StdCompilerBinRead>(restored, list_bytes);
		ASSERT_TRUE(restored.IsClear());
		auto pending = DecompileToBuf<StdCompilerBinWrite>(restored);
		ASSERT_EQ(list_bytes.getSize(), pending.getSize());
		EXPECT_EQ(0, std::memcmp(list_bytes.getData(), pending.getData(), pending.getSize()));
		ASSERT_TRUE(restored.DenumeratePointers(objects));
		EXPECT_FALSE(restored.DenumeratePointers(objects));
		EXPECT_EQ(scene.items.size(), restored.ObjectCount());
		EXPECT_EQ(scene.items[1], restored.GetObject());
		if (scene.items.size() == 3) EXPECT_EQ(scene.items[2], restored.GetObject(1));
		EXPECT_EQ(scene.items[0], restored.GetObject(restored.ObjectCount() - 1));

		C4ObjectRef optional;
		CompileFromBuf<StdCompilerBinRead>(optional, optional_bytes);
		optional.DenumeratePointers(objects);
		optional.DenumeratePointers(objects);
		EXPECT_EQ(scene.items.size() == 3 ? scene.items[2] : nullptr, optional.Get());

		auto *owner = scene.items[0];
		CompileFromBuf<StdCompilerBinRead>(owner->Action.Target, direct_bytes);
		owner->Command = new C4Command();
		owner->Command->cObj = owner;
		CompileFromBuf<StdCompilerBinRead>(mkParAdapt(*owner->Command, &values), command_bytes);
		owner->Denumerate(&values);
		EXPECT_EQ(scene.items[1], static_cast<C4Object *>(owner->Action.Target));
		EXPECT_EQ(scene.items[0], owner->Command->Target.Get());
		EXPECT_EQ(scene.items[1], owner->Command->Target2.Get());
		EXPECT_EQ(scene.items[1], owner->Command->Tx.getObj());
		EXPECT_EQ(scene.items[0], owner->Command->Data.getObj());

		C4ValueProviderX provider;
		CompileFromBuf<StdCompilerBinRead>(provider, animation_bytes);
		provider.DenumeratePointers(objects);
		ASSERT_TRUE(provider.Execute());
		EXPECT_EQ(itofix(speed), provider.Value);
	};
	ASSERT_NO_FATAL_FAILURE(restore(*a, 1));
	ASSERT_NO_FATAL_FAILURE(restore(*b, 3));
}

TEST(SimulationStep, SectionLoadRestoresOnlySurvivingEntries)
{
	C4StringTable strings;
	struct Entry final : C4PropListNumbered
	{
		explicit Entry(C4NumberedPropLists &ids) : C4PropListNumbered(ids) { AcquireNumber(); }
	};
	C4NumberedPropLists ids;
	std::vector<std::unique_ptr<Entry>> entries;
	for (int i = 0; i < 32; ++i) entries.push_back(std::make_unique<Entry>(ids));
	ids.ShelveNumberedPropLists();
	for (int i = 0; i < 32; ++i)
	{
		ASSERT_EQ(-1, entries[i]->Number);
		EXPECT_EQ(nullptr, ids.GetByNumber(i + 1));
	}
	// Remove a pending entry while its section is unloaded.
	entries.pop_back();
	ids.SetEnumerationIndex(100);
	Entry loaded(ids);
	ids.UnshelveNumberedPropLists();
	EXPECT_EQ(101, loaded.Number);
	EXPECT_EQ(&loaded, ids.GetByNumber(101));
	EXPECT_EQ(132, ids.GetEnumerationIndex());
	for (const auto &entry : entries)
		EXPECT_EQ(entry.get(), ids.GetByNumber(entry->Number));
}

TEST(SimulationStep, AlternatingWorldsMatchIsolatedTicks)
{
	C4StringTable strings;
	struct Probe : World
	{
		C4Object *falling = nullptr;

		void Init(int floor, int gravity, int seed)
		{
			auto &sim = simulation;
			sim.RandomStream.Seed(seed);
			auto &materials = sim.MaterialMap;
			materials.Map = std::make_unique<C4Material[]>(1);
			materials.Num = 1;
			materials.Map[0].Name = "Rock";
			materials.Map[0].Density = C4M_Solid;
			materials.Map[0].KeepSinglePixels = true;
			ASSERT_TRUE(sim.TextureMap.AddTexture("Plain", nullptr));
			ASSERT_TRUE(sim.TextureMap.AddEntry(1, "Rock", "Plain"));
			ASSERT_EQ(0, sim.TextureMap.Init());
			ASSERT_TRUE(sim.Landscape.InitEmpty(128, 96));
			sim.Landscape.SetGravity(itofix(gravity));
			sim.Objects.Init();
			for (int x = 30; x < 50; ++x)
				ASSERT_TRUE(sim.Landscape.SetPix2(x, floor, MatTex2PixCol(1), 0));

			InitCoreFunctionMap(&scripts, &sim.RandomStream);
			InitGameFunctionMap(sim);
			ASSERT_TRUE(scripts.GameScript.LoadData("Alternate", R"(
				local total;
				func Start()
				{
					total = 0;
					AddEffect("Sample", this, 1, 1, this);
				}
				func Floor()
				{
					var y = SimFlight(40, 20, 0, 10)[1];
					if (Material("Rock") != 0 || MaterialName(0) != "Rock" || GetMaterialCount(0) != 20) return -3;
					if (!GBackSolid(40, y) || GetMaterial(40, y) != 0 || GetTexture(40, y) != "Plain") return -1;
					if (!PathFree(40, 20, 40, y - 1) || PathFree2(40, 90, 40, 20)[1] != y) return -2;
					return y;
				}
				func FxSampleTimer(target, effect, int time)
				{
					total += Floor() + Random(1000) + FrameCounter();
					return FX_OK;
				}
				func Total() { return total; }
				func Lookup(int id) { return Object(id); }
			)", nullptr));
			scripts.Link(nullptr);
			ASSERT_EQ(0, scripts.errCnt);
			ASSERT_NO_FATAL_FAILURE(AddFallingObject(falling));
			scripts.GameScript.Call("Start", nullptr, true);
			ASSERT_NE(nullptr, scripts.GameScript.pScenarioEffects);
		}

		auto Tick()
		{
			auto &sim = simulation;
			C4Simulation::Hooks hooks;
			hooks.frameStarted = [&]
			{
				EXPECT_EQ(&scripts, &C4AulScriptEngine::Active());
				EXPECT_EQ(&sim.Landscape, &C4Landscape::Active());
				EXPECT_EQ(&sim.MaterialMap, &C4MaterialMap::Active());
				EXPECT_EQ(&sim.TextureMap, &C4TextureMap::Active());
				EXPECT_EQ(&sim.RandomStream, &SynchronizedRandom());
			};
			sim.Step(scenario.Weather, hooks);
			return std::make_tuple(sim.Clock.FrameCounter, falling->GetY(), falling->ydir,
			                       falling->Number, scripts.GameScript.pScenarioEffects->Number,
			                       scripts.NumberedPropLists.GetEnumerationIndex(),
			                       scripts.GameScript.Call("Total", nullptr, true).getInt(),
			                       sim.RandomStream.Count(), sim.RandomStream.Fingerprint());
		}
	};

	constexpr int frames = 40;
	using History = std::vector<decltype(std::declval<Probe &>().Tick())>;
	auto run = [&](History &history, int floor, int gravity, int seed)
	{
		auto world = std::make_unique<Probe>();
		ASSERT_NO_FATAL_FAILURE(world->Init(floor, gravity, seed));
		for (int i = 0; i < frames; ++i) history.push_back(world->Tick());
		EXPECT_EQ(floor - 2, world->falling->GetY());
		EXPECT_GE(world->simulation.RandomStream.Count(), frames);
	};
	History first, second;
	ASSERT_NO_FATAL_FAILURE(run(first, 60, 1, 42));
	ASSERT_NO_FATAL_FAILURE(run(second, 80, 2, 99));

	auto a = std::make_unique<Probe>();
	ASSERT_NO_FATAL_FAILURE(a->Init(60, 1, 42));
	auto b = std::make_unique<Probe>();
	ASSERT_NO_FATAL_FAILURE(b->Init(80, 2, 99));
	// The same numbers must resolve to different objects and effects.
	const int object_id = a->falling->Number;
	auto *effect_a = a->scripts.GameScript.pScenarioEffects;
	auto *effect_b = b->scripts.GameScript.pScenarioEffects;
	ASSERT_EQ(object_id, b->falling->Number);
	ASSERT_EQ(effect_a->Number, effect_b->Number);
	ASSERT_NE(object_id, effect_a->Number);
	auto &ids_a = a->scripts.NumberedPropLists;
	auto &ids_b = b->scripts.NumberedPropLists;
	EXPECT_EQ(effect_a, ids_a.GetByNumber(effect_a->Number));
	EXPECT_EQ(effect_b, ids_b.GetByNumber(effect_b->Number));
	EXPECT_EQ(a->falling, a->simulation.Objects.ObjectPointer(object_id));
	EXPECT_EQ(b->falling, b->simulation.Objects.ObjectPointer(object_id));
	EXPECT_EQ(a->falling, a->scripts.GameScript.Call("Lookup", &C4AulParSet(object_id), true).getObj());
	EXPECT_EQ(b->falling, b->scripts.GameScript.Call("Lookup", &C4AulParSet(object_id), true).getObj());

	// The binary reference contains only the number. Its load context
	// determines the target even when another engine is active.
	C4ValueNumbers numbers_a(ids_a), numbers_b(ids_b);
	auto round_trip = [&](C4PropList *source, C4PropList *other)
	{
		C4Value value = C4VPropList(source);
		auto bytes = DecompileToBuf<StdCompilerBinWrite>(mkParAdapt(value, &numbers_a));
		C4Value restored_a, restored_b;
		CompileFromBuf<StdCompilerBinRead>(mkParAdapt(restored_a, &numbers_a), bytes);
		CompileFromBuf<StdCompilerBinRead>(mkParAdapt(restored_b, &numbers_b), bytes);
		restored_a.Denumerate(&numbers_a);
		restored_b.Denumerate(&numbers_b);
		EXPECT_EQ(source, restored_a.getPropList());
		EXPECT_EQ(other, restored_b.getPropList());
	};
	round_trip(a->falling, b->falling);
	round_trip(effect_a, effect_b);

	// Query A between ticks while B still owns the active terrain.
	EXPECT_EQ(C4VInt(60), a->scripts.GameScript.Call("Floor", nullptr, true));
	EXPECT_EQ(C4VInt(80), b->scripts.GameScript.Call("Floor", nullptr, true));
	// A line crosses only the upper floor. The side entrance should settle
	// ten pixels above the last free pixel in the zone owner's landscape.
	auto check_geometry = [](Probe &world, int vertices, int entry_y)
	{
		C4Shape line;
		ASSERT_TRUE(line.AddVertex(40, 50));
		ASSERT_TRUE(line.AddVertex(40, 40));
		ASSERT_TRUE(line.LineConnect(world.simulation.Landscape, 40, 70, 0, 1, 40, 50));
		EXPECT_EQ(vertices, line.VtxNum);
		C4TransferZone zone;
		zone.Object = world.falling;
		zone.X = 41;
		zone.Y = 44;
		zone.Wdt = 4;
		zone.Hgt = 5;
		int x, y;
		ASSERT_TRUE(zone.GetEntryPoint(x, y, 35, 45));
		EXPECT_EQ(40, x);
		EXPECT_EQ(entry_y, y);
	};
	check_geometry(*a, 3, 49);
	check_geometry(*b, 2, 69);

	auto *previous = &SynchronizedRandom();
	for (int i = 0; i < frames; ++i)
	{
		SCOPED_TRACE(i);
		EXPECT_EQ(first[i], a->Tick());
		EXPECT_EQ(&b->scripts, &C4AulScriptEngine::Active());
		EXPECT_EQ(&b->simulation.Landscape, &C4Landscape::Active());
		EXPECT_EQ(&b->simulation.MaterialMap, &C4MaterialMap::Active());
		EXPECT_EQ(&b->simulation.TextureMap, &C4TextureMap::Active());
		EXPECT_EQ(previous, &SynchronizedRandom());
		EXPECT_EQ(second[i], b->Tick());
	}

	// Simulate a section load in A. B keeps its numbers and lookup table.
	const int index_b = ids_b.GetEnumerationIndex();
	ids_a.ShelveNumberedPropLists();
	EXPECT_EQ(nullptr, ids_a.GetByNumber(object_id));
	EXPECT_EQ(nullptr, ids_a.GetByNumber(effect_b->Number));
	EXPECT_EQ(b->falling, ids_b.GetByNumber(object_id));
	EXPECT_EQ(effect_b, ids_b.GetByNumber(effect_b->Number));
	ids_a.SetEnumerationIndex(100);
	ids_a.UnshelveNumberedPropLists();
	EXPECT_GT(a->falling->Number, 100);
	EXPECT_GT(effect_a->Number, 100);
	EXPECT_EQ(a->falling, ids_a.GetByNumber(a->falling->Number));
	EXPECT_EQ(effect_a, ids_a.GetByNumber(effect_a->Number));
	EXPECT_EQ(index_b, ids_b.GetEnumerationIndex());
	EXPECT_EQ(b->falling, ids_b.GetByNumber(object_id));
	a->simulation.Objects.DeleteObjects(true);
	EXPECT_EQ(b->falling, b->simulation.Objects.SafeObjectPointer(object_id));
}

TEST(SimulationStep, RunsWithoutApplication)
{
	ASSERT_FALSE(C4Application::HasInstance());
	ASSERT_FALSE(C4Game::HasActive());
	C4StringTable strings;
	auto world = std::make_unique<World>();
	auto &sim = world->simulation;
	EXPECT_FALSE(sim.Landscape.InitEmpty(0, 96));
	ASSERT_TRUE(sim.Landscape.InitEmpty(128, 96));
	EXPECT_FALSE(sim.Landscape.InitEmpty(32, 32));
	sim.Objects.Init();
	ASSERT_EQ(MNone, sim.Landscape.GetMat(40, 30));
	sim.RandomStream.Seed(42);
	auto &settings = world->scenario.Weather;
	settings.StartSeason.Set(0, 0, 0, 100);
	settings.YearSpeed.Set(200, 0, 0, 200);
	settings.Wind.Set(8, 0, -100, 100);
	settings.Climate.Set(50);
	sim.Weather.Init(settings, sim.RandomStream);

	InitCoreFunctionMap(&sim.Scripts, &sim.RandomStream);
	InitGameFunctionMap(sim);
	auto &script = sim.Scripts.GameScript;
	ASSERT_TRUE(script.LoadData("StepTest", R"(
		local global_ticks, scenario_ticks, object_ticks;
		func Start(object obj)
		{
			global_ticks = scenario_ticks = object_ticks = 0;
			AddEffect("ObjectTick", obj, 1, 35, this);
			AddEffect("First", nil, 1, 35, this);
			AddEffect("Second", this, 1, 35, this);
		}
		func FxObjectTickTimer(object target, effect, int time)
		{
			++object_ticks;
			return FX_OK;
		}
		func FxFirstTimer(target, effect, int time)
		{
			if (object_ticks == global_ticks + 1) ++global_ticks;
			if (time == 70) return FX_Execute_Kill;
			return FX_OK;
		}
		func FxSecondTimer(target, effect, int time)
		{
			if (global_ticks == scenario_ticks + 1 && FrameCounter() == time && GetSeason() == scenario_ticks)
			{
				++scenario_ticks;
				DoPlayerScore(0, 7);
			}
			if (time == 70) return FX_Execute_Kill;
			return FX_OK;
		}
		func Removed() { return GetPlayerCount() == 0 && GetPlayerName(0) == nil; }
		func Finished()
		{
			return object_ticks == 2 && global_ticks == 2 && scenario_ticks == 2 && FrameCounter() == 1000
			    && LandscapeWidth() == 128 && LandscapeHeight() == 96
			    && GetPlayerCount() == 1 && GetPlayerCount(C4PT_Script) == 1
			    && GetPlayerName(0) == "StepBot" && GetPlayerType(0) == C4PT_Script
			    && GetPlayerScore(0) == 14 && GetSeason() == 28 && GetWind(0, 0, true) == 8;
		}
	)", nullptr));
	sim.Scripts.Link(nullptr);
	ASSERT_EQ(0, sim.Scripts.errCnt);
	// Join a crewless script player through the same path used by the game.
	world->parameters.MaxPlayers = 1;
	auto packet = std::make_unique<C4ClientPlayerInfos>();
	auto info = std::make_unique<C4PlayerInfo>();
	ASSERT_TRUE(info->SetAsScriptPlayer("StepBot", 0x112233,
		C4PlayerInfo::PIF_NoScenarioInit | C4PlayerInfo::PIF_NoEliminationCheck, C4ID::None));
	info->SetID(1);
	packet->AddInfo(std::move(info));
	auto &infos = world->parameters.PlayerInfos;
	infos.MergeInfo(std::move(packet));
	auto *bot = infos.GetPlayerInfoByID(1);
	ASSERT_NE(nullptr, bot);
	auto *player = sim.Players.Join(nullptr, true, 0, nullptr, bot, nullptr);
	ASSERT_NE(nullptr, player);
	EXPECT_TRUE(bot->IsJoined());
	EXPECT_EQ(0, player->Number);
	EXPECT_EQ(12, player->GameJoinTime);
	EXPECT_FALSE(player->LocalControl);
	EXPECT_FALSE(player->Menu);
	C4PlayerInfo reserve;
	ASSERT_TRUE(reserve.SetAsScriptPlayer("ReserveBot", 0x445566, 0, C4ID::None));
	reserve.SetID(2);
	EXPECT_EQ(nullptr, sim.Players.Join(nullptr, true, 0, nullptr, &reserve, nullptr));
	EXPECT_FALSE(reserve.IsJoined());
	EXPECT_EQ(player, sim.Players.Get(0));

	auto &def = world->definition;
	def.Category = C4D_StaticBack;
	def.SetProperty(P_Plane, C4VInt(1));
	auto obj = std::make_unique<C4Object>(sim.Objects);
	ASSERT_TRUE(obj->Init(sim.Players, &def, nullptr, NO_OWNER, nullptr, 40, 30, 0, Fix0, Fix0, Fix0, NO_OWNER));
	ASSERT_TRUE(sim.Objects.Add(obj.get()));
	auto *placed = obj.release(); // the collection now owns the object
	auto handle = placed->GetHandle();
	ASSERT_EQ(1, world->host.added);
	script.Call("Start", &C4AulParSet(placed), true);
	ASSERT_NE(nullptr, placed->pEffects);
	ASSERT_NE(nullptr, sim.Scripts.pGlobalEffects);
	ASSERT_NE(nullptr, script.pScenarioEffects);

	C4Simulation::Hooks hooks;
	std::vector<std::string> phases;
	hooks.recordBlock = [&](const char (&name)[6]) { phases.emplace_back(name); };
	hooks.frameStarted = [&] { EXPECT_EQ(1, sim.Clock.FrameCounter); };
	sim.Step(settings, hooks);
	EXPECT_EQ(phases, (std::vector<std::string>{"Ticks", "ObjEx", "ObjCC", "ObjRs", "ObjRm",
	                                           "GEEx", "PXSEx", "MMvEx", "WtrEx", "LdsEx", "PlrEx"}));
	for (int i = 1; i < 70; ++i) sim.Step(settings, {});
	placed->AssignRemoval();
	EXPECT_EQ(nullptr, handle.Get());
	EXPECT_EQ(0, def.Count);
	for (int i = 70; i < 254; ++i) sim.Step(settings, {});
	EXPECT_EQ(0, world->host.removed);
	sim.Step(settings, {});
	EXPECT_EQ(1, world->host.removed);
	EXPECT_EQ(nullptr, sim.Objects.First);
	for (int i = 255; i < 1000; ++i) sim.Step(settings, {});
	EXPECT_EQ(5, sim.RandomStream.Count());
	EXPECT_EQ(nullptr, sim.Scripts.pGlobalEffects);
	EXPECT_EQ(nullptr, script.pScenarioEffects);
	EXPECT_EQ(C4Value(true), script.Call("Finished", nullptr, true));
	EXPECT_EQ(28, player->ProductionDelay);
	EXPECT_FALSE(player->Eliminated);
	ASSERT_TRUE(sim.Players.Remove(player, false, true));
	EXPECT_TRUE(bot->IsRemoved());
	EXPECT_EQ(C4Value(true), script.Call("Removed", nullptr, true));
	EXPECT_EQ(world->host.events, (std::vector<std::string>{
		"StepBot", "sound", "ReserveBot", "full", "evaluate", "unlink", "close", "sound", "refresh"}));
	world.reset();
	EXPECT_FALSE(C4Application::HasInstance());
	EXPECT_FALSE(C4Game::HasActive());
	EXPECT_FALSE(C4AulScriptEngine::HasActive());
}

TEST(SimulationStep, FallsThroughRemovedPlatform)
{
	ASSERT_FALSE(C4Application::HasInstance());
	ASSERT_FALSE(C4Game::HasActive());
	C4StringTable strings;
	auto world = std::make_unique<World>();
	auto &sim = world->simulation;
	InitCoreFunctionMap(&sim.Scripts, &sim.RandomStream);
	InitGameFunctionMap(sim);
	auto &script = sim.Scripts.GameScript;
	ASSERT_TRUE(script.LoadData("CollisionTest", R"(
		global func OnImpact(object obj, int mat, int vertex, int x, int y, int dir, int vx, int vy)
		{
			if (mat == 0 && x == 39 + 2 * vertex && vx == 0 && vy > 0)
			{
				if (obj.ImpactY != y) obj.Vertices = 0;
				obj.ImpactY = y;
				obj.Direction = dir;
				obj.Vertices |= 1 << vertex;
			}
		}
		func Landed(object obj, int y, int dir)
		{
			return obj.ImpactY == y && obj.Direction == dir && obj.Vertices == 3;
		}
	)", nullptr));
	sim.Scripts.Link(nullptr);
	ASSERT_EQ(0, sim.Scripts.errCnt);
	auto &materials = sim.MaterialMap;
	materials.Map = std::make_unique<C4Material[]>(1);
	materials.Num = 1;
	auto &rock = materials.Map[0];
	rock.Name = "Rock";
	rock.Density = C4M_Solid;
	rock.HitCallback = "OnImpact";
	materials.UpdateScriptPointers();
	ASSERT_TRUE(materials.HasObjectHitCallbacks);
	ASSERT_TRUE(sim.TextureMap.AddTexture("Plain", nullptr));
	ASSERT_TRUE(sim.TextureMap.AddEntry(1, "Rock", "Plain"));
	ASSERT_EQ(0, sim.TextureMap.Init());

	auto &land = sim.Landscape;
	ASSERT_TRUE(land.InitEmpty(128, 96));
	land.SetGravity(itofix(1));
	sim.Objects.Init();
	// One-pixel platforms expose tunnelling at speeds above one pixel per tick.
	for (int x = 30; x < 50; ++x)
	{
		ASSERT_TRUE(land.SetPix2(x, 60, MatTex2PixCol(1), 0));
		ASSERT_TRUE(land.SetPix2(x, 80, MatTex2PixCol(1), 0));
	}
	ASSERT_EQ(40, land.GetMatCount(0));
	ASSERT_EQ(C4M_Solid, land.GetDensity(40, 60));
	C4Object *falling = nullptr;
	ASSERT_NO_FATAL_FAILURE(world->AddFallingObject(falling));
	// A different active landscape must not supply gravity or collision pixels.
	C4Landscape other({materials, sim.TextureMap, sim.MassMover, sim.PXS, world->scenario.Game.Realism, world->scenario.Landscape,
	                   sim.RandomStream, sim.Trace});
	ASSERT_TRUE(other.InitEmpty(128, 96));
	other.SetGravity(Fix0);
	ASSERT_EQ(&other, &C4Landscape::Active());
	auto step = [&] { sim.Step(world->scenario.Weather, {}); };
	step();
	EXPECT_EQ(22, falling->GetY());
	for (int i = 1; i < 7; ++i) step();
	ASSERT_EQ(55, falling->GetY());
	step();
	ASSERT_EQ(58, falling->GetY());
	EXPECT_EQ(Fix0, falling->ydir);
	EXPECT_FALSE(falling->Mobile);
	EXPECT_EQ(2, falling->Shape.ContactCount);
	EXPECT_EQ(C4Value(true), script.Call("Landed", &C4AulParSet(falling, 60, int(CNAT_Bottom)), true));

	for (int x = 30; x < 50; ++x) ASSERT_TRUE(land.SetPix2(x, 60, 0, 0));
	EXPECT_EQ(20, land.GetMatCount(0));
	EXPECT_EQ(MNone, land.GetMat(40, 60));
	step();
	EXPECT_FALSE(falling->Mobile);
	step(); // frame 10 remobilizes idle objects
	EXPECT_TRUE(falling->Mobile);
	for (int i = 0; i < 6; ++i) step();
	EXPECT_EQ(40, falling->GetX());
	EXPECT_EQ(78, falling->GetY());
	EXPECT_EQ(Fix0, falling->ydir);
	EXPECT_EQ(C4Value(true), script.Call("Landed", &C4AulParSet(falling, 80, int(CNAT_Bottom)), true));
}

namespace
{
class LiquidStep : public testing::Test
{
protected:
	C4StringTable strings;
	std::unique_ptr<World> world;
	C4Object *body = nullptr;
	void SetUp() override
	{
		ASSERT_FALSE(C4Application::HasInstance());
		ASSERT_FALSE(C4Game::HasActive());
		world = std::make_unique<World>();
		auto &sim = world->simulation;
		InitCoreFunctionMap(&sim.Scripts, &sim.RandomStream);
		InitGameFunctionMap(sim);
		sim.Scripts.Link(nullptr);
		sim.RandomStream.Seed(42);
		sim.MaterialMap.Map = std::make_unique<C4Material[]>(1);
		sim.MaterialMap.Num = 1;
		// No reactions between water and air (material index -1).
		sim.MaterialMap.ppReactionMap = std::make_unique<C4MaterialReaction *[]>(4);
		auto &water = sim.MaterialMap.Map[0];
		water.Name = "Water";
		water.Density = C4M_Liquid;
		water.Instable = 1;
		ASSERT_TRUE(sim.TextureMap.AddTexture("Plain", nullptr));
		ASSERT_TRUE(sim.TextureMap.AddEntry(1, "Water", "Plain"));
		ASSERT_EQ(0, sim.TextureMap.Init());
		ASSERT_TRUE(sim.Landscape.InitEmpty(128, 96));
		sim.Landscape.SetGravity(itofix(1));
		sim.Objects.Init();
		for (int y = 40; y < 80; ++y)
			for (int x = 20; x < 60; ++x)
				ASSERT_TRUE(sim.Landscape.SetPix2(x, y, MatTex2PixCol(1), 0));

		auto &def = world->definition;
		def.Category = C4D_Object;
		def.SetProperty(P_Plane, C4VInt(1));
		def.Float = 1;
		def.Mass = 1;
		def.Shape.Set(-2, -2, 5, 4);
		auto obj = std::make_unique<C4Object>(sim.Objects);
		ASSERT_TRUE(obj->Init(sim.Players, &def, nullptr, NO_OWNER, nullptr, 40, 34, 0, Fix0, itofix(2), Fix0, NO_OWNER));
		ASSERT_TRUE(sim.Objects.Add(obj.get()));
		body = obj.release();
		body->DoCon(FullCon, true);
	}
};
}

TEST_F(LiquidStep, BuoyancyAndSurfaceDamping)
{
	auto &sim = world->simulation;
	C4Landscape dry({sim.MaterialMap, sim.TextureMap, sim.MassMover, sim.PXS, world->scenario.Game.Realism, world->scenario.Landscape,
	                 sim.RandomStream, sim.Trace});
	ASSERT_TRUE(dry.InitEmpty(128, 96));
	auto step = [&] { sim.Step(world->scenario.Weather, {}); };
	step();
	EXPECT_FALSE(body->InLiquid);
	step();
	ASSERT_TRUE(body->InLiquid);
	EXPECT_EQ(41, body->GetY());
	EXPECT_EQ(MNone, body->InMat); // material is sampled before motion
	EXPECT_EQ(itofix(4), body->ydir);
	step();
	EXPECT_EQ(0, body->InMat);
	EXPECT_EQ(itofix(4) - C4REAL100(80), body->ydir);
	EXPECT_TRUE(body->OCF & OCF_InLiquid);
	for (int i = 0; i < 20 && body->GetY() > 41; ++i) step();
	ASSERT_TRUE(body->InLiquid);
	ASSERT_LE(body->GetY(), 41);
	EXPECT_EQ(C4REAL100(-160), body->ydir);
	step();
	EXPECT_EQ(C4REAL100(-160) / 2, body->ydir);
	EXPECT_TRUE(world->host.splashes.empty());
	EXPECT_EQ(1600, sim.Landscape.GetMatCount(0));

	// Drain the column and check both the liquid flag and material sample.
	for (int y = 40; y < 80; ++y) ASSERT_TRUE(sim.Landscape.SetPix2(40, y, 0, 0));
	step();
	EXPECT_FALSE(body->InLiquid);
	EXPECT_EQ(MNone, body->InMat);
	step();
	EXPECT_FALSE(body->OCF & OCF_InLiquid);
	EXPECT_GT(body->ydir, Fix0);
}

TEST_F(LiquidStep, MassMoversResumeAfterIdleFrames)
{
	auto &sim = world->simulation;
	auto &movers = sim.MassMover;
	auto &land = sim.Landscape;
	SimulationScope scope(sim);
	for (int x : {30, 31})
	{
		ASSERT_EQ(0, movers.Count);
		const auto cursor = movers.CreatePtr;
		movers.Execute(land, sim.MaterialMap);
		EXPECT_EQ(cursor, movers.CreatePtr);
		ASSERT_TRUE(movers.Create(land, sim.MaterialMap, x, 50));
		ASSERT_EQ(1, movers.Count);
		// Removing the target makes the next visit retire this mover.
		ASSERT_TRUE(land.SetPix2(x, 50, 0, 0));
		movers.Execute(land, sim.MaterialMap);
		EXPECT_EQ(0, movers.Count);
	}
}

TEST_F(LiquidStep, SplashUsesOwningWorldOncePerEntry)
{
	auto &sim = world->simulation;
	body->OwnMass = 5;
	body->UpdateMass();
	body->ForcePosition(itofix(40), itofix(48));
	C4RandomStream unrelated;
	C4RandomScope scope(unrelated);
	C4Landscape dry({sim.MaterialMap, sim.TextureMap, sim.MassMover, sim.PXS, world->scenario.Game.Realism, world->scenario.Landscape,
	                 unrelated, sim.Trace});
	ASSERT_TRUE(dry.InitEmpty(128, 96));
	ASSERT_TRUE(body->OCF & OCF_HitSpeed2);
	body->UpdateInLiquid();
	ASSERT_TRUE(body->InLiquid);
	body->UpdateInLiquid();
	EXPECT_EQ(2u, world->host.bubbles.size());
	EXPECT_EQ(std::vector<bool>{false}, world->host.splashes);
	EXPECT_EQ(8, sim.RandomStream.Count());
	EXPECT_EQ(0, unrelated.Count());
	EXPECT_EQ(1598, sim.Landscape.GetMatCount(0));
	EXPECT_EQ(2, sim.PXS.GetCount(0, 40, 39, 1, 1));
	EXPECT_EQ(0, dry.GetMatCount(0));

	EXPECT_EQ(4, sim.MassMover.Count); // both neighbors of each extracted pixel
	sim.Step(world->scenario.Weather, {});
	EXPECT_EQ(0, sim.MassMover.Count);
	EXPECT_EQ(2, sim.PXS.GetCount(0));
	EXPECT_EQ(12, sim.RandomStream.Count()); // two air drift draws per droplet
	EXPECT_EQ(0, unrelated.Count());
	EXPECT_EQ(1u, world->host.splashes.size());
}

TEST(SimulationStep, MovingPlatformCarriesPassengersAndRestoresTerrain)
{
	ASSERT_FALSE(C4Game::HasActive());
	ASSERT_FALSE(C4Application::HasInstance());
	C4StringTable strings;
	auto world = std::make_unique<World>();
	auto &sim = world->simulation;
	InitCoreFunctionMap(&sim.Scripts, &sim.RandomStream);
	InitGameFunctionMap(sim);
	InitObjectFunctionMap(&sim.Scripts);
	auto &script = sim.Scripts.GameScript;
	ASSERT_TRUE(script.LoadData("PlatformTest", R"(
		func Standing(object obj, int bottom)
		{
			return obj->GetContact(0, bottom) == bottom && !obj->Stuck() && obj->Stuck(0, 1);
		}
	)", nullptr));
	sim.Scripts.Link(nullptr);
	ASSERT_EQ(0, sim.Scripts.errCnt);
	auto &materials = sim.MaterialMap;
	auto load = [](C4MaterialMap &map, C4TextureMap &textures, std::initializer_list<const char *> names)
	{
		map.Num = static_cast<int32_t>(names.size());
		map.Map = std::make_unique<C4Material[]>(map.Num);
		ASSERT_TRUE(textures.AddTexture("Plain", nullptr));
		int index = 0;
		for (auto name : names)
		{
			auto &mat = map.Map[index];
			mat.Name = name;
			if (mat.Name == "Rock") mat.Density = C4M_Solid;
			else if (mat.Name == "Water") mat.Density = C4M_Liquid;
			else if (mat.Name != "Tunnel") mat.Density = C4M_Vehicle;
			mat.KeepSinglePixels = true;
			ASSERT_TRUE(textures.AddEntry(++index, name, "Plain"));
		}
		ASSERT_EQ(0, textures.Init());
		ASSERT_TRUE(map.CrossMapMaterials(textures, "Rock"));
	};
	// Pixel 1 is solid in the platform world and one-way in the other.
	C4MaterialMap alternate(sim.Scripts);
	C4TextureMap textures(alternate);
	ASSERT_NO_FATAL_FAILURE(load(materials, sim.TextureMap, {"Vehicle", "HalfVehicle", "Rock", "Tunnel"}));
	ASSERT_NO_FATAL_FAILURE(load(alternate, textures, {"HalfVehicle", "Tunnel", "Water", "Vehicle", "Rock"}));
	ASSERT_EQ(0, materials.System.vehicle);
	ASSERT_EQ(3, alternate.System.vehicle);
	EXPECT_EQ(MNone, materials.System.water);
	EXPECT_EQ(2, alternate.System.water);
	EXPECT_EQ(2, materials.System.earth);
	EXPECT_EQ(4, alternate.System.earth);
	EXPECT_EQ(4, sim.TextureMap.DefaultBkgMatTex(3));
	EXPECT_EQ(2, textures.DefaultBkgMatTex(5));
	EXPECT_EQ(1, sim.TextureMap.GetIndexMatTex("Vehicle"));
	EXPECT_EQ(4, textures.GetIndexMatTex("Vehicle"));
	auto &land = sim.Landscape;
	ASSERT_TRUE(land.InitEmpty(128, 96));
	land.SetGravity(Fix0);
	sim.Objects.Init();
	ASSERT_TRUE(land.SetPix2(40, 50, 3, 0)); // covered by the left edge
	ASSERT_TRUE(land.SetPix2(50, 49, 3, 0)); // blocks the second passenger

	auto &platformDef = world->definition;
	platformDef.Category = C4D_Object;
	platformDef.SetProperty(P_Plane, C4VInt(1));
	platformDef.Shape.Set(0, 0, 16, 1);
	platformDef.pSolidMask = std::make_unique<CSurface8>();
	ASSERT_TRUE(platformDef.pSolidMask->Create(16, 1));
	for (int x = 0; x < 16; ++x) platformDef.pSolidMask->SetPix(x, 0, 0xff);
	platformDef.SolidMask.Set(0, 0, 16, 1, 0, 0);
	auto &passengerDef = world->passenger;
	passengerDef.Category = C4D_Object;
	passengerDef.SetProperty(P_Plane, C4VInt(2));
	passengerDef.Shape.Set(0, 0, 1, 1);
	ASSERT_TRUE(passengerDef.Shape.AddVertex(0, 0));
	passengerDef.Shape.SetVertexCNAT(0, CNAT_Bottom);

	auto place = [&](C4Def &def, int x, int y, int speed) -> C4Object *
	{
		auto obj = std::make_unique<C4Object>(sim.Objects);
		if (!obj->Init(sim.Players, &def, nullptr, NO_OWNER, nullptr, x, y, 0, itofix(speed), Fix0, Fix0, NO_OWNER))
			return nullptr;
		if (!sim.Objects.Add(obj.get())) return nullptr;
		auto *placed = obj.release();
		placed->DoCon(FullCon, true);
		return placed;
	};
	auto *platform = place(platformDef, 40, 50, 2);
	ASSERT_NE(nullptr, platform);
	auto *rider = place(passengerDef, 44, 49, 0);
	auto *blocked = place(passengerDef, 48, 49, 0);
	ASSERT_NE(nullptr, rider);
	ASSERT_NE(nullptr, blocked);
	ASSERT_EQ(16, land.GetMatCount(materials.System.vehicle));

	C4Landscape other({alternate, textures, sim.MassMover, sim.PXS, world->scenario.Game.Realism, world->scenario.Landscape,
	                   sim.RandomStream, sim.Trace});
	ASSERT_TRUE(other.InitEmpty(128, 96));
	// A late texture entry must update only the landscape using its map.
	ASSERT_TRUE(sim.TextureMap.AddEntry(6, "Rock", "Plain"));
	EXPECT_EQ(2, land.GetPixMat(6));
	EXPECT_EQ(MNone, other.GetPixMat(6));
	ASSERT_TRUE(textures.AddEntry(6, "Water", "Plain"));
	EXPECT_EQ(C4M_Liquid, other.GetPixDensity(6));
	EXPECT_EQ(C4M_Solid, land.GetPixDensity(6));
	const C4Rect bounds(0, 0, 128, 96);
	other.RemoveSolidMasks(bounds);
	EXPECT_EQ(1, land.GetPix(40, 50));
	other.PutSolidMasks(bounds);
	land.RemoveSolidMasks(bounds);
	EXPECT_EQ(3, land.GetPix(40, 50));
	EXPECT_EQ(0, land.GetPix(41, 50));
	land.PutSolidMasks(bounds);
	EXPECT_EQ(C4Value(true), script.Call("Standing", &C4AulParSet(rider, int(CNAT_Bottom)), true));

	sim.Step(world->scenario.Weather, {});
	EXPECT_EQ(42, platform->GetX());
	EXPECT_EQ(46, rider->GetX());
	EXPECT_EQ(48, blocked->GetX());
	EXPECT_EQ(3, land.GetPix(40, 50));
	EXPECT_EQ(0, land.GetPix(41, 50));
	EXPECT_EQ(1, land.GetPix(57, 50));
	EXPECT_EQ(0, other.GetMatCount(alternate.System.vehicle));
	platform->MovePosition(1, 0);
	EXPECT_EQ(46, rider->GetX()); // carried at most once in the same frame
	sim.Step(world->scenario.Weather, {});
	EXPECT_EQ(48, rider->GetX());
	// An overlapping mask must keep its pixels when the lower mask goes away.
	auto *overlap = place(platformDef, 54, 50, 0);
	ASSERT_NE(nullptr, overlap);
	EXPECT_EQ(25, land.GetMatCount(materials.System.vehicle));
	platform->SetSolidMask(0, 0, 0, 0, 0, 0);
	EXPECT_EQ(16, land.GetMatCount(materials.System.vehicle));
	EXPECT_EQ(0, land.GetPix(53, 50));
	EXPECT_EQ(1, land.GetPix(54, 50));
	overlap->SetSolidMask(0, 0, 0, 0, 0, 0);
	EXPECT_EQ(0, land.GetMatCount(materials.System.vehicle));
	EXPECT_EQ(2, land.GetMatCount(2));
}
