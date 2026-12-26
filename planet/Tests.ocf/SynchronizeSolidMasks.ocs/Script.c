/* Solid masks next to loose material and solid masks that overlap. Saving and
   loading the game or joining it synchronizes it once more, which updates all
   masks. That must not change anything, see tools/ci_savegame.py. */

func CreateDoor(int x, int y)
{
	var door = CreateObject(StoneDoor, x, y);
	door->SetPosition(x, y);
	return door;
}

static overlapping;

func Initialize()
{
	ClearFreeRect(0, 0, LandscapeWidth(), LandscapeHeight());
	// A basin with water on both sides of a door
	DrawMaterialQuad("Brick", 20, 60, 180, 60, 180, 150, 20, 150);
	ClearFreeRect(40, 60, 120, 70);
	DrawMaterialQuad("Water", 40, 90, 160, 90, 160, 130, 40, 130);
	CreateDoor(80, 110);
	CreateDoor(120, 110)->SetHalfVehicleSolidMask(true);
	// Doors that share pixels, partly in water
	DrawMaterialQuad("Brick", 220, 60, 380, 60, 380, 150, 220, 150);
	ClearFreeRect(240, 60, 120, 70);
	DrawMaterialQuad("Water", 240, 90, 300, 90, 300, 130, 240, 130);
	overlapping = [CreateDoor(298, 110), CreateDoor(300, 110), CreateDoor(302, 105)];
	ScheduleCall(nil, Scenario.RemoveDoors, 130);
	ScheduleCall(nil, Scenario.RemoveDoors, 150);
	ScheduleCall(nil, Scenario.RemoveDoors, 170);
}

func InitializePlayer(int player)
{
	// Only the masks matter: without crew the player is eliminated.
	while (GetPlayer(player)->GetCrew()) GetPlayer(player)->GetCrew()->RemoveObject();
}

func RemoveDoors()
{
	overlapping[0]->RemoveObject();
	RemoveArrayIndex(overlapping, 0);
}
