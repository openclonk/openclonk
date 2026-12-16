// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4StateDigest.h"

#include "game/C4Simulation.h"
#include "landscape/C4Landscape.h"
#include "lib/C4Random.h"
#include "object/C4Command.h"
#include "object/C4GameObjects.h"
#include "script/C4Effect.h"
#include "object/C4Object.h"
#include "player/C4Player.h"
#include "player/C4PlayerList.h"

namespace
{
// FNV-1a over explicit bytes. Never hash pointers, struct padding or interned IDs.
struct Digest
{
	uint64_t value = 14695981039346656037ULL;

	void Byte(uint8_t b) { value = (value ^ b) * 1099511628211ULL; }
	void Int(uint32_t n)
	{
		for (int shift = 0; shift < 32; shift += 8)
			Byte(static_cast<uint8_t>(n >> shift));
	}
	void Object(const C4Object *obj) { Int(obj ? obj->Number : -1); }

	void Lifecycle(const C4Object &obj)
	{
		Object(&obj);
		Object(obj.Layer);
		for (auto *cmd = obj.Command; cmd; cmd = cmd->Next)
		{
			Byte(1);
			Int(cmd->Command);
			Object(cmd->Target.Get());
			Object(cmd->Target2.Get());
			Int(cmd->Finished);
		}
		Byte(0);
		for (auto *effect = obj.pEffects; effect; effect = effect->pNext)
		{
			Byte(1);
			Int(effect->Number);
			Int(effect->iPriority);
			Int(effect->iTime);
			Int(effect->iInterval);
		}
		Byte(0);
	}
};
}

// Expensive, opt-in diagnostics only. Preserve execution order within lists.
std::string StateDigest(const C4Simulation &simulation)
{
	Digest objects, motion, players, terrain, lifecycle;
	for (const auto *obj : simulation.Objects)
	{
		if (!obj->Status) continue;
		lifecycle.Lifecycle(*obj);
		objects.Object(obj);
		for (const char *id = obj->id.ToString(); *id; ++id) objects.Byte(*id);
		objects.Byte(0);
		objects.Int(obj->Owner);
		objects.Int(obj->Energy);
		objects.Int(obj->GetCon());
		objects.Object(obj->Contained);
		objects.Int(obj->Action.Dir);
		objects.Int(obj->Action.ComDir);
		objects.Int(obj->Action.Time);
		objects.Int(obj->Action.Phase);
		objects.Object(obj->Action.Target);
		objects.Object(obj->Action.Target2);

		motion.Object(obj);
		for (auto v : {obj->GetFixedX(), obj->GetFixedY(), obj->GetFixedR(), obj->xdir, obj->ydir, obj->rdir})
			motion.Int(fixtoi(v, 65536));
	}
	lifecycle.Object(nullptr);
	for (const auto *obj : simulation.Objects.InactiveObjects)
	{
		lifecycle.Lifecycle(*obj);
		for (const char *id = obj->id.ToString(); *id; ++id) lifecycle.Byte(*id);
		lifecycle.Byte(0);
		lifecycle.Int(obj->Owner);
		lifecycle.Int(obj->GetX());
		lifecycle.Int(obj->GetY());
		lifecycle.Object(obj->Contained);
	}
	for (auto *player = simulation.Players.First; player; player = player->Next)
	{
		players.Int(player->Number);
		players.Int(player->Wealth);
		players.Int(player->Eliminated);
		players.Object(player->Cursor);
		for (const auto *crew : player->Crew) players.Object(crew);
		players.Int(-1);
	}

	const auto &land = simulation.Landscape;
	const int width = land.GetWidth(), height = land.GetHeight();
	terrain.Int(width);
	terrain.Int(height);
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			terrain.Byte(land._GetPix(x, y));
			terrain.Byte(land._GetBackPix(x, y));
		}

	return FormatString("StateDigest frame=%d objects=%016" PRIx64 " motion=%016" PRIx64
	     " players=%016" PRIx64 " terrain=%016" PRIx64 " rng=%016" PRIx64 " lifecycle=%016" PRIx64,
	     simulation.Clock.FrameCounter, objects.value, motion.value, players.value, terrain.value, simulation.RandomStream.Fingerprint(), lifecycle.value);
}

void LogStateDigest(const C4Simulation &simulation)
{
	LogF("%s", StateDigest(simulation).c_str());
}
