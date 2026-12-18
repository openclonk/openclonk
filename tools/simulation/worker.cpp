// Distributed under the ISC license. See COPYING.
#include <openclonk/Simulation.h>
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
using openclonk::Simulation;
using Clock = std::chrono::steady_clock;

struct Worker
{
	std::unique_ptr<Simulation> world;
	Simulation::Checkpoint saved;
	int remaining = 100000;

	std::string execute(std::istringstream &in)
	{
		std::string op, name;
		int a, b, c;
		std::uint32_t number;
		in.exceptions(std::ios::failbit | std::ios::badbit);
		in >> op;
		if (op == "load")
		{
			std::string materials;
			in >> std::quoted(name) >> std::quoted(materials) >> number;
			if (world) throw std::logic_error("Already loaded");
			world = std::make_unique<Simulation>(name, materials, number);
			return {};
		}
		if (!world) throw std::logic_error("Load a scenario first");
		auto &sim = *world;
		if (op == "step")
		{
			in >> a;
			if (a < 0 || a > remaining) throw std::invalid_argument("Frame budget exceeded");
			remaining -= a;
			const auto start = Clock::now();
			for (int i = 0; i < a; ++i) sim.step();
			return std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
		}
		if (op == "save")
		{
			auto checkpoint = sim.save();
			if (!checkpoint) throw std::runtime_error("Checkpoint unavailable");
			saved = std::move(checkpoint);
			return {};
		}
		if (op == "restore")
		{
			if (!saved) throw std::logic_error("No checkpoint");
			world = std::make_unique<Simulation>(saved);
			return {};
		}
		if (op == "digest") return sim.digest();
		if (op == "objects") return std::to_string(sim.objectCount());
		if (op == "particles") return std::to_string(sim.particles());
		if (op == "size") return std::to_string(sim.width()) + " " + std::to_string(sim.height());
		if (op == "join")
		{
			in >> std::quoted(name) >> number;
			return std::to_string(sim.join(name, number));
		}
		if (op == "spawn")
		{
			in >> std::quoted(name) >> a >> b >> c;
			return std::to_string(sim.spawn(name, a, b, c));
		}
		in >> a;
		if (op == "position")
		{
			auto pos = sim.position(a);
			return std::to_string(pos.x) + " " + std::to_string(pos.y);
		}
		if (op == "container") return std::to_string(sim.container(a));
		in >> b;
		if (op == "crew") return std::to_string(sim.crew(a, b));
		if (op == "recruit") return std::to_string(sim.recruit(a, b));
		if (op == "enter") return std::to_string(sim.enter(a, b));
		if (op == "material") return sim.material(a, b);
		if (op == "paint")
		{
			in >> std::quoted(name);
			return std::to_string(sim.paint(a, b, name));
		}
		if (op == "move")
		{
			in >> c;
			return std::to_string(sim.moveTo(a, b, c));
		}
		throw std::invalid_argument("Unknown operation");
	}
};
}

int main()
{
	Worker worker;
	std::string line;
	while (std::getline(std::cin, line))
	{
		try
		{
			std::istringstream in(line);
			auto result = worker.execute(in);
			std::cout << "OK " << result << std::endl;
		}
		catch (const std::exception &error)
		{
			std::string message = error.what();
			std::replace_if(message.begin(), message.end(), [](char ch) { return ch == '\n' || ch == '\r'; }, ' ');
			std::cout << "ERROR " << message << std::endl;
		}
	}
}
