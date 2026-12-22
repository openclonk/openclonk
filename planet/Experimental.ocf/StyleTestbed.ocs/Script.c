/**
	Style Testbed
	Places a curated lineup of core OpenClonk structures, vegetation, vehicles,
	tools, and cave lighting for side-by-side visual art-direction evaluation.
*/

protected func Initialize()
{
	// Surface terrace is at world_y ~= 304 (map_y 38 * MapZoom 8).
	var surface_y = 304;

	// --- Core Structures ---
	PlaceOnGround(Flagpole, 240, surface_y);
	PlaceOnGround(WoodenCabin, 340, surface_y);
	PlaceOnGround(Sawmill, 470, surface_y);
	PlaceOnGround(ToolsWorkshop, 610, surface_y);
	PlaceOnGround(Foundry, 750, surface_y);
	PlaceOnGround(WindGenerator, 890, surface_y);

	// --- Vehicles & Containers ---
	PlaceOnGround(Lorry, 980, surface_y);
	PlaceOnGround(Chest, 1030, surface_y);
	PlaceOnGround(Barrel, 1065, surface_y);
	PlaceOnGround(Crate, 1095, surface_y);

	// --- Vegetation Lineup ---
	PlaceOnGround(Tree_Coniferous, 1150, surface_y);
	PlaceOnGround(Tree_Coniferous2, 1215, surface_y);
	PlaceOnGround(Tree_Deciduous, 1295, surface_y);
	PlaceOnGround(Fern, 1180, surface_y);
	PlaceOnGround(Grass, 1245, surface_y);
	PlaceOnGround(Flower, 1265, surface_y);
	PlaceOnGround(Mushroom, 1345, surface_y);

	// --- Tools Showcase (in front of ToolsWorkshop) ---
	var tools = [Pickaxe, Shovel, Axe, Hammer, Lantern, DynamiteBox];
	for (var i = 0; i < GetLength(tools); ++i)
		CreateObject(tools[i], 555 + i * 22, surface_y - 8, NO_OWNER);

	// --- Underground Gallery Lighting (map_y = 62..75 -> world_y = 496..600) ---
	var gallery_y = 588;
	for (var tx = 200; tx <= 1200; tx += 200)
	{
		var torch = CreateObject(Torch, tx, gallery_y, NO_OWNER);
		if (torch)
			torch->AttachToWall(true);
	}

	// Underground reference props in the gallery for cave contrast checks.
	CreateObject(Lorry, 420, gallery_y, NO_OWNER);
	CreateObject(Chest, 880, gallery_y, NO_OWNER);
	return;
}

private func PlaceOnGround(id def, int x, int approx_y)
{
	var y = approx_y;
	while (y > 0 && GBackSolid(x, y))
		y--;
	while (y < LandscapeHeight() && !GBackSolid(x, y))
		y++;
	return CreateObjectAbove(def, x, y, NO_OWNER);
}

protected func InitializePlayer(int plr)
{
	var clonk = GetPlayer(plr)->GetCrew(0);
	if (clonk)
	{
		clonk->SetPosition(280, 285);
		clonk->CreateContents(Shovel);
		clonk->CreateContents(Pickaxe);
		clonk->CreateContents(Torch);
	}
	return;
}
