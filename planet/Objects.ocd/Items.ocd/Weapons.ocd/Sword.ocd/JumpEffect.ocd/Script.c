/**
	JumpEffect
	Visual.
*/

local Name = "$Name$";
local Description = "$Description$";

local last_from;

func Initialize()
{
	this.Plane = 200;
	SetClrModulation(RGBa(255, 255, 255, 100));
}

func Point(from, to)
{
	if (from == nil) from = last_from;
	else last_from = from;
	
	var my_size = 10;
	var dx = WorldDeltaX(from.x, to.x), dy = WorldDeltaY(from.y, to.y);
	var dis = Distance(dx, dy);
	var angle = Angle(0, 0, dx, dy);
	var midpoint_x = (2 * from.x + dx) / 2;
	var midpoint_y = (2 * from.y + dy) / 2;
	var s = (dis * 100) / my_size;
	var stretch = (1100 * s) / 100;
	
	SetObjDrawTransform(500, 0, 0, 0, stretch, 0, 0);
	SetR(angle);
	SetPosition(midpoint_x, midpoint_y);
}

func FadeOut()
{
	AddEffect("QuickFade", this, 1, 1, this);
}

func FxQuickFadeTimer(target, effect, time)
{
	var fade = time * 6;
	if (fade > 90)
	{
		RemoveObject();
		return -1;
	}
	
	SetClrModulation(RGBa(255, 255, 255, 100 - fade));
}