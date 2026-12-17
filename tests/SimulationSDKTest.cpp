// Distributed under the ISC license. See COPYING.
#include <openclonk/Simulation.h>
#include <filesystem>
#include <stdexcept>
#include <gtest/gtest.h>

namespace
{
using openclonk::Simulation;
const auto root = std::filesystem::path(__FILE__).parent_path().parent_path() / "planet";
const auto materials = (root / "Material.ocg").string();

TEST(SimulationSDK, IndependentWorlds)
{
	const auto path = (root / "Tests.ocf/LocalDefsOnly.ocs").string();
	Simulation::Checkpoint saved;
	{
		Simulation source(path, materials, 17);
		const int a = source.join("Blue", 0x1122ff);
		const int b = source.join("Green", 0x22ff11);
		ASSERT_NE(a, b);
		source.spawn("Clonk", 30, 30, a);
		source.spawn("Clonk", 60, 30, b);
		ASSERT_TRUE(source.paint(10, 10, "Earth"));
		saved = source.save();
		ASSERT_TRUE(saved);
	}
	// The snapshot owns everything it needs beyond the source world's lifetime.
	auto first = std::make_unique<Simulation>(saved);
	Simulation second(saved);
	// A rejected load must leave both already running worlds intact.
	EXPECT_THROW(Simulation((root / "Tests.ocf/Random.ocs").string(), materials, 17), std::runtime_error);
	EXPECT_EQ(2, second.objectCount());
	EXPECT_EQ(first->digest(), second.digest());
	ASSERT_TRUE(first->paint(10, 10, ""));
	EXPECT_TRUE(first->material(10, 10).empty());
	EXPECT_EQ("Earth", second.material(10, 10));
	ASSERT_FALSE(second.paint(-1, 0, "Earth"));
	ASSERT_FALSE(second.paint(10, 10, "NoSuchMaterial"));
	first->step();
	second.step();
	EXPECT_NE(first->digest(), second.digest());
	first.reset();
	Simulation control(saved);
	control.step();
	EXPECT_EQ(control.digest(), second.digest());
}

TEST(SimulationSDK, ScheduledLava)
{
	Simulation world((root / "Tests.ocf/PXSAndSmoke.ocs").string(), materials, 42);
	// The authored bitmap has a vertical tunnel through solid earth.
	ASSERT_EQ(800, world.width());
	ASSERT_EQ(400, world.height());
	EXPECT_EQ("Tunnel", world.material(280, 280));
	EXPECT_EQ("Earth", world.material(560, 280));
	EXPECT_EQ(0, world.particles());
	for (int i = 0; i < 3; ++i) world.step();
	EXPECT_GT(world.particles(), 0);
}

TEST(SimulationSDK, LineObject)
{
	Simulation world((root / "Issues.ocf/issue1263.ocs").string(), materials, 42);
	EXPECT_EQ(1, world.objectCount());
	for (int i = 0; i < 10; ++i) world.step();
}

TEST(SimulationSDK, Crew)
{
	Simulation world((root / "Experimental.ocf/OCTier.ocs").string(), materials, 42);
	ASSERT_EQ(4, world.objectCount());
	const int player = world.join("Blue", 0x1122ff);
	const int crew = world.crew(player);
	ASSERT_NE(0, crew);
	ASSERT_EQ(5, world.objectCount());
	const int passenger = world.spawn("OCTier", 50, 50, player);
	ASSERT_TRUE(world.recruit(player, passenger));
	ASSERT_TRUE(world.enter(passenger, crew));
	EXPECT_EQ(crew, world.container(passenger));
	ASSERT_TRUE(world.moveTo(crew, 120, 100));
	auto checkpoint = world.save();
	ASSERT_TRUE(checkpoint);
	Simulation copy(checkpoint);
	ASSERT_EQ(crew, copy.crew(player));
	ASSERT_EQ(crew, copy.container(passenger));
	for (int i = 0; i < 90; ++i)
	{
		world.step();
		copy.step();
		ASSERT_EQ(world.digest(), copy.digest()) << i;
	}
	EXPECT_GT(world.position(crew).x, 48);
}
}
