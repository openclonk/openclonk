/**
	Ambient Light Test
	Cycles through SetAmbientColor and SetAmbientBrightness combinations
	with surface objects, sky, underground tunnel, and dynamic lights.
*/

static g_presets;
static g_preset_index;

func Initialize()
{
	g_presets = [
		{ name = "Default white (100%)", brightness = 100, color = RGB(255, 255, 255) },
		{ name = "Warm sunset (100%)", brightness = 100, color = RGB(255, 130, 50) },
		{ name = "Warm sunset (50%)", brightness = 50, color = RGB(255, 130, 50) },
		{ name = "Night blue (15%)", brightness = 15, color = RGB(80, 120, 255) },
		{ name = "Alien green (80%)", brightness = 80, color = RGB(90, 255, 110) },
		{ name = "Dark color normalized (100%)", brightness = 100, color = RGB(40, 20, 10) },
		{ name = "Black fallback to white (100%)", brightness = 100, color = RGB(0, 0, 0) },
		{ name = "Zero ambient + blue (0%)", brightness = 0, color = RGB(80, 120, 255) }
	];
	g_preset_index = 0;

	// Surface props (meshes + sprites) to check ambient tinting across render paths.
	CreateObject(WoodenCabin, 160, 208, NO_OWNER);
	CreateObject(Tree_Coniferous, 80, 208, NO_OWNER);
	CreateObject(Tree_Deciduous, 460, 174, NO_OWNER);

	// Surface dynamic light (warm) to check blending with ambient color & brightness.
	var surface_light = CreateObject(Dummy, 320, 196, NO_OWNER);
	surface_light->SetLightRange(110, 55);
	surface_light->SetLightColor(RGB(255, 200, 100));

	// Underground dynamic light inside the cave (ambient == 0) to verify it stays unaffected.
	var cave_light = CreateObject(Dummy, 320, 304, NO_OWNER);
	cave_light->SetLightRange(120, 60);
	cave_light->SetLightColor(RGB(255, 160, 80));

	ApplyPreset(0);
	AddEffect("AmbientCycle", nil, 1, 70);
}

func InitializePlayer(int plr)
{
	var crew = GetPlayer(plr)->GetCrew(0);
	crew->SetPosition(280, 196);
	crew->SetLightRange(80, 40);
	crew->SetLightColor(RGB(255, 220, 160));
}

global func FxAmbientCycleTimer(object target, proplist effect, int time)
{
	g_preset_index = (g_preset_index + 1) % GetLength(g_presets);
	ApplyPreset(g_preset_index);
	return FX_OK;
}

global func ApplyPreset(int index)
{
	var preset = g_presets[index];
	SetAmbientBrightness(preset.brightness);
	SetAmbientColor(preset.color);

	var got_brightness = GetAmbientBrightness();
	var got_color = GetAmbientColor();
	if (got_brightness != preset.brightness)
		FatalError(Format("GetAmbientBrightness() returned %d, expected %d (preset: %s)", got_brightness, preset.brightness, preset.name));
	if (got_color != preset.color)
		FatalError(Format("GetAmbientColor() returned %x, expected %x (preset: %s)", got_color, preset.color, preset.name));

	CustomMessage(Format("%s | Brightness: %d | Color: %06x", preset.name, got_brightness, got_color & 0xffffff), nil, NO_OWNER, 0, 40, nil, nil, nil, MSG_Top);
}
