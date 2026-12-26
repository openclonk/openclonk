local Name = "Slab";
local Plane = 100;
local BorderBound = 0;

local ActMap = {
	Float = {
		Prototype = Action,
		Name = "Float",
		Procedure = DFA_FLOAT,
		Speed = 100,
		Accel = 20,
		Decel = 20,
		Length = 1,
		Delay = 1,
		NextAction = "Float",
		FacetBase = 1
	}
};

func Initialize()
{
	SetAction("Float");
	SetComDir(COMD_None);
}
