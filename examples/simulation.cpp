// Distributed under the ISC license. See COPYING.
#include <openclonk/Simulation.h>
#include <iostream>
#include <stdexcept>

int main(int argc, char **argv)
try
{
	if (argc != 2) throw std::invalid_argument("Usage: simulation-example <planet>");
	const std::string root = argv[1];
	openclonk::Simulation game(root + "/Tests.ocf/LocalDefsOnly.ocs", root + "/Material.ocg", 42);
	const int player = game.join("Blue", 0x1122ff);
	const int object = game.spawn("Clonk", 30, 30, player);
	if (!game.paint(10, 10, "Earth") || game.material(10, 10) != "Earth")
		throw std::runtime_error("Terrain edit failed");
	for (int i = 0; i < 10; ++i) game.step();
	openclonk::Simulation copy(game.save());
	for (int i = 0; i < 20; ++i)
	{
		game.step();
		copy.step();
		if (game.digest() != copy.digest()) throw std::runtime_error("Checkpoint divergence");
	}
	std::cout << game.width() << " x " << game.height() << ", object " << object << ", " << game.digest() << '\n';
	return 0;
}
catch (const std::exception &error)
{
	std::cerr << error.what() << '\n';
	return 1;
}
