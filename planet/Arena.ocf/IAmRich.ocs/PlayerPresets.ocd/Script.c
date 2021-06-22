/** Settlement player presets. @author Maikel, Marky */

protected func Definition(def type)
{
	AddProperties(Player, {
		GiveAllKnowledge = type.GiveAllKnowledge,
		GiveBasicKnowledge = type.GiveBasicKnowledge,
		GivePumpingKnowledge = type.GivePumpingKnowledge,
		GiveFarmingKnowledge = type.GiveFarmingKnowledge,
		GiveWeaponryKnowledge = type.GiveWeaponryKnowledge,
		GiveArtilleryKnowledge = type.GiveArtilleryKnowledge,
		GiveAdvancedKnowledge = type.GiveAdvancedKnowledge,
		GiveAirKnowledge = type.GiveAirKnowledge
	});
}

public func GiveAllKnowledge()
{
	this->GiveBasicKnowledge();
	this->GivePumpingKnowledge();
	this->GiveFarmingKnowledge();
	this->GiveWeaponryKnowledge();
	this->GiveArtilleryKnowledge();
	this->GiveAdvancedKnowledge();
	this->GiveAirKnowledge();
}

public func GiveBasicKnowledge()
{
	var knowledge = [
		// Basic structures for a settlement and production of tools and explosives.
		Flagpole, Basement, WindGenerator, SteamEngine, Compensator, Sawmill, Foundry, Elevator, ToolsWorkshop, ChemicalLab, Chest, WoodenBridge,
		// Basic tools for mining and tree chopping and loam production.
		Shovel, Hammer, Axe, Pickaxe, Barrel, Bucket, Torch, Lantern,
		// The basic resources.
		Metal, Loam, GoldBar,
		// Some of the basic explosives.
		Dynamite, DynamiteBox,
		// Some basic vehicles which aid in the settlement construction.
		Lorry
	];
	this->GiveKnowledge(knowledge);
}

public func GivePumpingKnowledge()
{
	var knowledge = [
		// Stuff needed for pumping.
		Pump, Pipe
	];
	this->GiveKnowledge(knowledge);
}

public func GiveFarmingKnowledge()
{
	var knowledge = [
		// Structures needed to process farming materials.
		Kitchen, Loom,
		// Basic tools for farming.
		Sickle,
		// Processed goods.
		Cloth, Flour, Bread
	];
	this->GiveKnowledge(knowledge);
}

public func GiveWeaponryKnowledge()
{
	var knowledge = [
		// Armory to construct the weapons.
		Armory,
		// Weapons and explosives.
		Bow, Arrow, FireArrow, BombArrow, Club, Sword, Javelin, Shield, Blunderbuss, LeadBullet, IronBomb, GrenadeLauncher, PowderKeg, Helmet, SmokeBomb,
		// Artillery vehicles.
		Catapult, Cannon
	];
	this->GiveKnowledge(knowledge);
}

public func GiveArtilleryKnowledge()
{
	var knowledge = [
		// Stuff to set up artillery.
		Armory, PowderKeg, Catapult, Cannon
	];
	this->GiveKnowledge(knowledge);
}

public func GiveAdvancedKnowledge()
{
	var knowledge = [
		// Inventors lab to construct the items.
		InventorsLab, Loom,
		// Advanced items in tools workshop and needed materials.
		Ropeladder, MetalBarrel, PowderKeg, WallKit, Cloth, DivingHelmet,
		// Advanced items in inventors lab.
		TeleGlove, WindBag, GrappleBow, Boompack, Balloon,
	];
	this->GiveKnowledge(knowledge);
}

public func GiveAirKnowledge()
{
	var knowledge = [
		// Shipyard to construct the vehicles.
		Shipyard, Loom,
		// Materials needed.
		Cloth,
		// Airship and plane.
		Airship, Airplane
	];
	this->GiveKnowledge(knowledge);
}
