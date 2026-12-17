// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4Simulation.h"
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

#include "game/C4SimulationScope.h"
#include <openclonk/Simulation.h>

#include <stdexcept>

namespace openclonk
{
namespace
{
std::shared_ptr<C4StringTable> strings()
{
	static std::weak_ptr<C4StringTable> shared;
	auto table = shared.lock();
	if (!table) shared = table = std::make_shared<C4StringTable>();
	return table;
}

struct Host final : C4PlayerHost, C4ObjectPresentation, C4AulErrorHandler
{
	C4PlayerControlDefs controls;
	std::string error;
	void OnError(const char *msg) override { error = msg; }
	void OnWarning(const char *) override {}
	std::unique_ptr<C4MainMenu> CreateMenu() override { return nullptr; }
	C4PlayerControlDefs &ControlDefs() override { return controls; }
	C4Network2Stats *Statistics() const override { return nullptr; }
	void SetSoundModifier(int, C4PropList *) override {}
	void LogJoinFailure(JoinFailure, int) override {}
	void LogJoin(const char *, bool) override {}
	void Pause() override {}
	void PlayerJoinFinished() override {}
	int StartupPlayerCount() const override { return 0; }
	int GameTime() const override { return 0; }
	void EvaluatePlayer(C4Player &) override {}
	void PlayerUnlinked(int) override {}
	void CloseViewports(int, bool) override {}
	void RefreshMenus() override {}
	bool NetworkEnabled() const override { return false; }
	bool IsControlReplay() const override { return false; }
	void ObjectAdded(C4ObjectList &, C4ObjectLink &) override {}
	void ObjectRemoved(C4ObjectList &, C4ObjectLink &) override {}
	void ContainerChanged(C4Object &, C4Object *, C4Object *) override {}
	void InitAudibility(C4Object &) override {}
	void ReleaseParticles(C4Object &) override {}
	void ActionSound(C4Object &, const char *, bool) override {}
	void PlaySplash(C4Object &, bool) override {}
	void ShowBirthday(C4Object &, int) override {}
	void ClearMessages(C4Object &) override {}
	void UpdateLight(C4Object &) override {}
	void RemoveLight(C4Object &) override {}
};

struct Content
{
	std::shared_ptr<C4StringTable> table;
	std::string scenario, materials;
	std::uint32_t seed;
	std::vector<std::pair<std::string, std::uint32_t>> players;
};
}

struct Simulation::Snapshot
{
	Content content;
	std::shared_ptr<const C4Simulation::Checkpoint> state;
};

struct Simulation::World
{
	Content content;
	Host host;
	C4AulScriptEngine scripts;
	C4GameParameters parameters;
	C4Scenario scenario;
	C4TransferZones zones;
	C4Simulation sim{parameters, host, scenario, scripts, {host, zones, [this](C4Object *obj)
	{
		scripts.AulExec.ClearPointers(obj);
		sim.Players.ClearPointers(obj);
		sim.Objects.ClearObjectReferences(obj);
	}, [](int, int) {}}};

	World(Content input, const C4Simulation::Checkpoint *resume) : content(std::move(input))
	{
		scripts.RegisterErrorHandler(&host);
		parameters.MaxPlayers = C4MaxPlayer;
		auto players = std::move(content.players);
		content.players.clear();
		for (const auto &[name, color] : players) join(name, color);
		if (!sim.LoadScenario(content.scenario.c_str(), content.materials.c_str(), content.seed, resume))
			throw std::runtime_error("Cannot load " + content.scenario + " " + host.error);
	}

	int join(const std::string &name, std::uint32_t color)
	{
		SimulationScope scope(sim);
		auto packet = std::make_unique<C4ClientPlayerInfos>();
		packet->SetAdd();
		auto info = std::make_unique<C4PlayerInfo>();
		const int id = static_cast<int>(content.players.size()) + 1;
		if (id > parameters.MaxPlayers || name.empty() || !info->SetAsScriptPlayer(name.c_str(), color,
		    C4PlayerInfo::PIF_NoScenarioInit | C4PlayerInfo::PIF_NoEliminationCheck, C4ID::None))
			throw std::invalid_argument("Invalid script player or player limit reached");
		info->SetID(id);
		packet->AddInfo(std::move(info));
		parameters.PlayerInfos.MergeInfo(std::move(packet));
		auto *player = sim.Players.Join(nullptr, true, 0, nullptr, parameters.PlayerInfos.GetPlayerInfoByID(id), nullptr);
		if (!player) throw std::runtime_error("Player join failed");
		content.players.emplace_back(name, color);
		return player->Number;
	}
};

Simulation::Simulation(const std::string &scenario, const std::string &materials, std::uint32_t seed)
	: world(std::make_unique<World>(Content{strings(), scenario, materials, seed, {}}, nullptr)) {}

Simulation::Simulation(const Checkpoint &checkpoint)
{
	if (!checkpoint) throw std::invalid_argument("Empty checkpoint");
	world = std::make_unique<World>(checkpoint->content, checkpoint->state.get());
}

Simulation::~Simulation() = default;

void Simulation::step()
{
	world->sim.Step(world->scenario.Weather, {});
	if (!world->host.error.empty()) throw std::runtime_error(world->host.error);
}

std::string Simulation::digest() const { return StateDigest(world->sim); }

Simulation::Checkpoint Simulation::save() const
{
	auto state = world->sim.SaveCheckpoint();
	if (!state) return {};
	return std::make_shared<Snapshot>(Snapshot{world->content, std::move(state)});
}

int Simulation::join(const std::string &name, std::uint32_t color) { return world->join(name, color); }

int Simulation::spawn(const std::string &definition, int x, int y, int owner)
{
	auto &sim = world->sim;
	SimulationScope scope(sim);
	if (owner != NO_OWNER && !sim.Players.Get(owner)) throw std::invalid_argument("Unknown player");
	auto *def = sim.Definitions.ID2Def(C4ID(definition));
	auto *obj = sim.NewObject(def, nullptr, owner, nullptr, x, y, 0, Fix0, Fix0, Fix0, FullCon, owner, false);
	if (!obj) throw std::runtime_error("Cannot create " + definition);
	return obj->Number;
}

bool Simulation::recruit(int player, int object)
{
	auto &sim = world->sim;
	SimulationScope scope(sim);
	auto *owner = sim.Players.Get(player);
	auto *obj = sim.Objects.SafeObjectPointer(object);
	return owner && obj && obj->Owner == player && owner->SetObjectCrewStatus(obj, true);
}

bool Simulation::moveTo(int object, int x, int y)
{
	auto &sim = world->sim;
	SimulationScope scope(sim);
	auto *obj = sim.Objects.SafeObjectPointer(object);
	if (!obj) return false;
	obj->SetCommand(C4CMD_MoveTo, nullptr, x, y);
	return obj->Command != nullptr;
}

Simulation::Position Simulation::position(int object) const
{
	auto *obj = world->sim.Objects.SafeObjectPointer(object);
	if (!obj) throw std::invalid_argument("Unknown object");
	return {obj->GetX(), obj->GetY()};
}

int Simulation::width() const { return world->sim.Landscape.GetWidth(); }
int Simulation::height() const { return world->sim.Landscape.GetHeight(); }

std::string Simulation::material(int x, int y) const
{
	if (x < 0 || y < 0 || x >= width() || y >= height()) throw std::out_of_range("Outside landscape");
	auto &sim = world->sim;
	SimulationScope scope(sim);
	int mat = sim.Landscape.GetMat(x, y);
	return mat == MNone ? "" : sim.MaterialMap.Map[mat].Name;
}

bool Simulation::paint(int x, int y, const std::string &material)
{
	if (x < 0 || y < 0 || x >= width() || y >= height()) return false;
	auto &sim = world->sim;
	SimulationScope scope(sim);
	int pixel = 0;
	if (!material.empty())
	{
		int mat = sim.MaterialMap.Get(material.c_str());
		if (mat == MNone) return false;
		pixel = sim.MaterialMap.Map[mat].DefaultMatTex;
	}
	return sim.Landscape.SetPix2(x, y, pixel, sim.Landscape.GetBackPix(x, y));
}
}
