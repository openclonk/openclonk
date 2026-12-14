// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "game/C4StateDigest.h"

#include "game/C4Simulation.h"
#include "landscape/C4Landscape.h"
#include "lib/C4Random.h"
#include "object/C4GameObjects.h"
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
};
}

// Expensive, opt-in diagnostics only. Preserve execution order within lists.
void LogStateDigest(const C4Simulation &simulation)
{
	Digest objects, motion, players, terrain;
	for (const auto *obj : simulation.Objects)
	{
		if (!obj->Status) continue;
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

	LogF("StateDigest frame=%d objects=%016" PRIx64 " motion=%016" PRIx64
	     " players=%016" PRIx64 " terrain=%016" PRIx64 " rng=%016" PRIx64,
	     simulation.Clock.FrameCounter, objects.value, motion.value, players.value, terrain.value, RandomFingerprint());
}
