/**
	Bullet trail
	Draws a trail to any object. That object should fly straight or so fast
	that it looks like it because the trail itself is only drawn straight.
	Any projectile can use the trail by calling (after creating it):
	
	Set(object bullet, int width, int length)
	
	while width is the width of the trail, length the length of the trail and
	projectile itself. The trail will be removed when the projectile is gone.
	The color is always a light-grey. However each frame, ~TrailColor(int time)
	is called in the projectile which can return the color modulation.
	
	@author Newton, Maikel
*/

local for_bullet;
local width, length;
local speed, rotation;
local last_x, last_y, distance;

public func Set(object bullet, int wdt, int lgt)
{
	// Store the bullet for which this trail is made.
	for_bullet = bullet;

	// Change plane to be just behind bullet.
	this.Plane = for_bullet.Plane - 1;

	// Store trail properties.
	width = 1000 * wdt / ActMap.Travel.Wdt;
	length = 1000 * lgt / ActMap.Travel.Hgt;
	var xdir = for_bullet->GetXDir(1000);
	var ydir = for_bullet->GetYDir(1000);
	speed = Max(1, Distance(0, 0, xdir, ydir) / ActMap.Travel.Hgt);
	rotation = Angle(0, 0, xdir, ydir);
	last_x = for_bullet->GetX();
	last_y = for_bullet->GetY();
	distance = 0;

	// Copy bullet's motion.
	SetPosition(last_x, last_y);
	SetXDir(xdir, 1000);
	SetYDir(ydir, 1000);
	SetAction("Travel");
	SetComDir(COMD_None);
	return;
}

// Fraction of the next frame before reaching an open edge, in thousandths.
// A fast trail can cross the engine removal boundary in a single step.
private func EdgeTime(int pos, int velocity, int extent)
{
	if (!velocity) return 1000;
	var remaining = pos;
	if (velocity > 0) remaining = extent * 1000 - pos;
	if (remaining >= Abs(velocity)) return 1000;
	return Max(0, remaining) * 1000 / Abs(velocity);
}

private func UpdateTrail()
{
	if (!for_bullet) return Remove();

	var dx = GetXDir(1000), dy = GetYDir(1000), time = 1000;
	if (!LandscapeWrapX()) time = EdgeTime(GetX(1000), dx, LandscapeWidth());
	if (!LandscapeWrapY()) time = Min(time, EdgeTime(GetY(1000), dy, LandscapeHeight()));
	if (time < 1000)
	{
		// Hold the tip at the border while the visible tail catches up.
		SetPosition(GetX(1000) + dx * time / 1000, GetY(1000) + dy * time / 1000, false, 1000);
		DrawTransform();
		length = Min(length, 1000 * distance / ActMap.Travel.Hgt);
		return Remove();
	}

	// Display.
	DrawTransform();
	// Adjust trail color as specified in bullet.
	if (for_bullet)
	{
		var trail_color = for_bullet->~TrailColor(GetActTime());
		if (trail_color != nil)
			SetClrModulation(for_bullet->~TrailColor(GetActTime()));			
	}
	return;
}

public func RemoveTrail()
{
	// Reduce trail length by its speed every frame.
	length = Max(0, length - speed);
	// Display.
	DrawTransform();
	// Remove trail if its length is zero.
	if (length <= 0)
		return RemoveObject();
	return;
}

public func Hit()
{
	// Remove trail if it hit something.
	return Remove();
}

private func Remove()
{
	SetXDir(0);
	SetYDir(0);
	return SetAction("Remove");
}

public func DrawTransform()
{
	// Determine length, width and position of the trail.
	// Accumulate short steps so a full lap cannot collapse the trail.
	distance += WorldDistance(last_x, last_y, GetX(), GetY());
	last_x = GetX();
	last_y = GetY();
	var relative_length = 1000 * distance / ActMap.Travel.Hgt;

	var h = Min(length, relative_length);

	var fsin = -Sin(rotation, 1000);
	var fcos = Cos(rotation, 1000);

	var xoff = -ActMap.Travel.Wdt * width / 2 + 750;
	var yoff = 0;

	// Set object draw transformation.
	var draw_width = +fcos * width / 1000;
	var draw_height = +fcos * h / 1000;
	var xskew = +fsin * h / 1000;
	var yskew = -fsin * width / 1000;
	var xadjust = (+fcos * xoff + fsin * yoff) / 1000;
	var yadjust = (-fsin * xoff + fcos * yoff) / 1000;
	return SetObjDrawTransform(draw_width, xskew, xadjust, yskew, draw_height, yadjust);
}

public func SaveScenarioObject() { return false; }


/*-- Properties --*/

local Plane = 300;

local ActMap = {
	Travel = {
		Prototype = Action,
		Name = "Travel",
		Procedure = DFA_FLOAT,
		NextAction = "Travel",
		Length = 1,
		Delay = 1,
		X = 0,
		Y = 0,
		Wdt = 5,
		Hgt = 25,
		OffX = 0,
		OffY = 2,
		StartCall = "UpdateTrail"
	},
	Remove = {
		Prototype = Action,
		Name = "Remove",
		Procedure = DFA_FLOAT,
		NextAction = "Remove",
		Length = 1,
		Delay = 1,
		X = 0,
		Y = 0,
		Wdt = 5,
		Hgt = 25,
		OffX = 0,
		OffY = 2,
		StartCall = "RemoveTrail"
	}
};
