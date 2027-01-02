/**
	Grass 
	Is placed just behind the landscape.
	
	@authors
*/

protected func Initialize()
{
	DoCon(Random(50));
	if (Random(2))
		SetGraphics("1");
	return;
}

public func Incineration()
{
	Destroy();
	return;
}

public func CanBeHitByShockwaves() { return true; }

public func OnShockwaveHit()
{	
	Destroy();
	return true;
}

private func Destroy()
{
	CreateParticle("Grass", 0, 0, PV_Random(-20, 20), PV_Random(-20, 10), PV_Random(30, 100), Particles_Straw(), 30);
	RemoveObject();
}

// Place some grass at the surface in the given area. The amount determines the density.
public func Place(int amount, proplist area)
{
	// Definition call.
	if (this != Grass)
		return;
	var rectangle = Shape->LandscapeRectangle();
	if (area) 
		rectangle = area->GetBoundingRectangle(); 
		
	var grass_list = [];
	var sky = Material("Sky"), earth = Material("Earth");
	var y_step = 3;
	for (var x = rectangle.x; x <= rectangle.x + rectangle.wdt; x += 9)
	{
		// The material below one point is the material at the next point.
		var mat, mat_below = GetMaterial(x, rectangle.y);
		for (var y = rectangle.y; y <= rectangle.y + rectangle.hgt; y += y_step)
		{
			mat = mat_below;
			mat_below = GetMaterial(x, y + y_step);
			if (mat == sky && mat_below == earth)
			{
				if (Random(100) < amount)
				{
					var grass =	CreateObjectAbove(Grass, x, y + 1);
					PushBack(grass_list, grass);
				}
			}
		}
	}
	return grass_list;
}

// OUTDATED: use Grass->Place() instead, this function will be removed at some point.
global func PlaceGrass(int amount, int start, int end, int height, int bottom)
{
	if (!start)
		start = 0;
	if (!end)
		end = LandscapeWidth();
	if (!height)
		height = 0;
	if (!bottom)
		bottom = LandscapeHeight();
		
	// Coordinates are relative to the calling object, if there is any.
	var off_x = AbsX(0), off_y = AbsY(0);
	var sky = Material("Sky"), earth = Material("Earth");
	var y_step = 3;
	var x = start, y; 
	while (x < end)
	{
		y = height;
		// The material below one point is the material at the next point.
		var mat, mat_below = GetMaterial(x + off_x, y + off_y);
		while (y < bottom)
		{
			mat = mat_below;
			mat_below = GetMaterial(x + off_x, y + y_step + off_y);
			if (mat == sky && mat_below == earth)
				if (Random(100) < amount)
					CreateObjectAbove(Grass, x + off_x, y + 1 + off_y, NO_OWNER);
			y += y_step;
		}
		x += 9;
	}
}

public func SaveScenarioObject(props)
{
	if (!inherited(props, ...)) return false;
	props->Remove("Con");
	return true;
}


/*-- Properties --*/

local Name = "$Name$";
local Plane = -1;
local Placement = 0;
local BlastIncinerate = 1;
