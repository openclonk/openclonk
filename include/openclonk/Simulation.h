// Distributed under the ISC license. See COPYING.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace openclonk
{
class Simulation
{
public:
	struct Snapshot;
	using Checkpoint = std::shared_ptr<const Snapshot>;

	Simulation(const std::string &scenario, const std::string &materials, std::uint32_t seed);
	explicit Simulation(const Checkpoint &checkpoint);
	~Simulation();

	Simulation(const Simulation &) = delete;
	Simulation &operator=(const Simulation &) = delete;

	void step();
	std::string digest() const;
	Checkpoint save() const;
	int particles() const;
	int objectCount() const;
	int width() const;
	int height() const;
	int join(const std::string &name, std::uint32_t color);
	int spawn(const std::string &definition, int x, int y, int owner = -1);
	bool recruit(int player, int object);
	int crew(int player, int index = 0) const;
	bool enter(int object, int container);
	int container(int object) const;
	bool moveTo(int object, int x, int y);
	struct Position { int x, y; };
	Position position(int object) const;
	std::string material(int x, int y) const;
	bool paint(int x, int y, const std::string &material);
private:
	struct World;
	std::unique_ptr<World> world;
};
}
