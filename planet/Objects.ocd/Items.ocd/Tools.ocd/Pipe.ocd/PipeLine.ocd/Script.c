/**
	Pipe line

	@author ST-DDT, Marky
*/

local pipe_kit;
local is_air_pipe = false;
local flow_material, flow_style, displaced_liquid;

private func Initialize()
{
	SetAction("Connect");
	SetVertexXY(0, GetX(), GetY());
	SetVertexXY(1, GetX(), GetY());
	SetNeutral();
}

// Greyish colour
public func SetNeutral()
{
	this.LineColors = [RGB(80, 80, 120), RGB(80, 80, 120)];
	is_air_pipe = false;
	ClearLiquidFlow();
}

// Reddish colour.
// Please to not change otherwise people with dyschromatopsia will hunt you down.
public func SetDrain()
{
	this.LineColors = [RGB(238, 102, 0), RGB(238, 102, 0)];
	is_air_pipe = false;
}

// Greenish colour.
// Please to not change otherwise people with dyschromatopsia will hunt you down.
public func SetSource()
{
	this.LineColors = [RGB(102, 136, 34), RGB(102, 136, 34)];
	is_air_pipe = false;
}

// Blueish colour.
public func SetAir()
{
	this.LineColors = [RGB(0, 153, 255), RGB(0, 153, 255)];
	is_air_pipe = true;
	ClearLiquidFlow();
}

// Returns true if this object is a functioning pipe.
public func IsPipeLine()
{
	return GetAction() == "Connect";
}

public func IsAirPipe()
{
	return this.is_air_pipe;
}

// Returns whether this pipe is connected to an object.
// Returns only actually connected objects if the parameter 'strict' is true.
public func IsConnectedTo(object obj, bool strict)
{
	return GetActionTarget(0) == obj || GetActionTarget(1) == obj || (!strict && pipe_kit == obj);
}

// Returns the object which is connected to obj through this pipe.
public func GetConnectedObject(object obj)
{
	if (GetActionTarget(0) == obj)
		return GetActionTarget(1);
	if (GetActionTarget(1) == obj)
		return GetActionTarget(0);
	return;
}

// Switches connection from connected_to to another obj.
public func SwitchConnection(object connected_to, object obj)
{
	var target0 = GetActionTarget(0), target1 = GetActionTarget(1);

	if (target0 == connected_to) target0 = obj;
	if (target1 == connected_to) target1 = obj;
	
	SetActionTargets(target0, target1);
}

// Saves the pipe object that created this line.
public func SetPipeKit(object obj)
{
	pipe_kit = obj;
}

public func GetPipeKit()
{
	if (pipe_kit)
	{
		return pipe_kit;
	}
	else
	{
		FatalError("Unexpected error: This pipe has lost its pipe kit!");
	}
}


private func OnLineBreak(bool no_msg)
{
	Sound("Objects::LineSnap");
	if (!no_msg)
		BreakMessage();

	if (GetPipeKit())
	{
		GetPipeKit()->SetNeutralPipe();
		if (GetActionTarget(0)) GetActionTarget(0)->~OnPipeDisconnect(GetPipeKit());
		if (GetActionTarget(1)) GetActionTarget(1)->~OnPipeDisconnect(GetPipeKit());
	}
	
	return;
}

private func OnLineChange()
{
	// Notify action targets about line change.
	var act1 = GetActionTarget(0);
	var act2 = GetActionTarget(1);	
	if (act1) act1->~OnPipeLengthChange(this);
	if (act2) act2->~OnPipeLengthChange(this);
	// Break line if it is too long.
	var length = GetPipeLength();
	if (length > this.PipeMaxLength)
	{
		OnLineBreak();
		RemoveObject();
	}
	else if (this.LineSections && GetLength(this.LineSections) && this.LineSections[-1][1] + LineSectionOffset > length)
	{
		var shortened = ShiftLiquidSections(0, length);
		for (var i = GetLength(shortened) - 1; i >= 0; --i)
		{
			if (!displaced_liquid) displaced_liquid = [];
			PushFront(displaced_liquid, shortened[i]);
		}
	}
	return;
}

// Returns the length between all the vertices.
public func GetPipeLength()
{
	return GetLineLength();
}

// A section is [start, end, graphics, tint, texture origin, material].
// One pixel of its length carries one unit of liquid.
private func ClearLiquidFlow()
{
	if (this.LineSections)
		for (var section in this.LineSections)
			SpillLiquidSection(section, section[0] + LineSectionOffset + (section[1] - section[0]) / 2);
	if (displaced_liquid)
		for (var section in displaced_liquid)
			SpillLiquidSection(section, GetPipeLength());
	this.LineSections = nil;
	LineSectionOffset = 0;
	displaced_liquid = nil;
	this.LineReverse = false;
	flow_material = nil;
	flow_style = nil;
}

private func SpillLiquidSection(array section, int distance)
{
	var material = section[5];
	if (!material) return;
	if (Material(material) < 0)
	{
		var liquid = GetDefinition(material);
		if (!liquid) return;
		material = liquid->GetLiquidMaterial();
	}
	if (Material(material) < 0) return;

	// Vertices are world coordinates. The line object stays where it was created.
	var dir = 1, i = 0;
	if (this.LineReverse) { dir = -1; i = GetVertexNum() - 1; }
	var x = GetVertex(i, VTX_X), y = GetVertex(i, VTX_Y);
	for (i += dir; i >= 0 && i < GetVertexNum(); i += dir)
	{
		var nx = GetVertex(i, VTX_X), ny = GetVertex(i, VTX_Y);
		var length = Distance(x, y, nx, ny);
		if (distance < length)
		{
			x += (nx - x) * distance / length;
			y += (ny - y) * distance / length;
			break;
		}
		distance -= length;
		x = nx;
		y = ny;
	}
	CastPXS(material, section[1] - section[0], 6, x - GetX(), y - GetY());
}

public func HasLiquidFlow()
{
	return !!this.LineSections || !!displaced_liquid;
}

// Advance the line by step pixels. Return the portions that cross the
// far end, in the order in which they occupy the next line.
public func TransportLiquidFlow(object from, int step, array incoming)
{
	if (is_air_pipe || !from || !IsConnectedTo(from, true)) return incoming;
	var reverse = from == GetActionTarget(1);
	var length = GetPipeLength();
	if (reverse != this.LineReverse)
	{
		if (this.LineSections)
		{
			var reversed = [], end = length - LineSectionOffset;
			for (var i = GetLength(this.LineSections) - 1; i >= 0; --i)
			{
				var section = this.LineSections[i];
				PushBack(reversed, [end - section[1], end - section[0], section[2], section[3], end - section[4], section[5]]);
			}
			this.LineSections = reversed;
			LineSectionOffset = 0;
		}
		this.LineReverse = reverse;
		// The old outlet is now the inlet. Push its backlog through the hose
		// before new input, so only liquid at the new outlet can leave first.
		if (displaced_liquid)
		{
			var backlog = [], amount = 0;
			for (var i = GetLength(displaced_liquid) - 1; i >= 0; --i)
			{
				var section = displaced_liquid[i];
				var size = section[1] - section[0];
				PushBack(backlog, [amount, amount + size, nil, nil, 0, section[5]]);
				amount += size;
			}
			displaced_liquid = AdvanceLiquidSections(amount, length, backlog);
			if (!GetLength(displaced_liquid)) displaced_liquid = nil;
		}
	}
	return AdvanceLiquidSections(step, length, incoming);
}

private func AdvanceLiquidSections(int step, int length, array incoming)
{
	var outgoing = ShiftLiquidSections(step, length);
	if (incoming)
		for (var i = GetLength(incoming) - 1; i >= 0; --i)
		{
			var section = incoming[i];
			if (section[1] > length)
				PushFront(outgoing, [Max(0, section[0] - length), section[1] - length, nil, nil, section[4] - length, section[5]]);
			if (section[0] < length)
			{
				section[1] = Min(section[1], length);
				PrependLiquidSection(section);
			}
		}
	return outgoing;
}

public func TakeDisplacedLiquid()
{
	var displaced = displaced_liquid;
	displaced_liquid = nil;
	return displaced;
}

private func PrependLiquidSection(array section)
{
	var material = section[5];
	if (!material) return;
	// Incoming coordinates are absolute. Store runs relative to the moving origin.
	section[0] -= LineSectionOffset;
	section[1] -= LineSectionOffset;
	section[4] -= LineSectionOffset;
	var sections = this.LineSections ?? [];
	var first = sections[0];
	if (first && first[0] == section[1] && first[5] == material)
		first[0] = section[0];
	else
	{
		if (flow_material != material)
		{
			flow_material = material;
			flow_style = GetLiquidHoseStyle(material);
		}
		section[2] = flow_style[0];
		section[3] = flow_style[1];
		PushFront(sections, section);
	}
	this.LineSections = sections;
}

private func ShiftLiquidSections(int shift, int length)
{
	var outgoing = [];
	var sections = this.LineSections;
	if (!sections) return outgoing;
	// Only the ordered suffix crossing the outlet needs to be touched.
	LineSectionOffset += shift;
	var limit = length - LineSectionOffset;
	var count = GetLength(sections);
	while (count)
	{
		var section = sections[count - 1];
		// Visual-only sections from older saves carry no liquid.
		if (!section[5]) { --count; continue; }
		if (section[1] <= limit) break;
		var excess = [Max(0, section[0] - limit), section[1] - limit, nil, nil, section[4] - limit, section[5]];
		if (!GetLength(outgoing)) outgoing[0] = excess;
		else PushFront(outgoing, excess);
		if (section[0] < limit)
		{
			section[1] = limit;
			break;
		}
		--count;
	}
	if (!count)
	{
		this.LineSections = nil;
		LineSectionOffset = 0;
	}
	else
	{
		if (count < GetLength(sections)) SetLength(sections, count);
		// Bound relative coordinates even if the pump runs indefinitely.
		if (LineSectionOffset >= 1000000)
		{
			for (var section in sections)
			{
				section[0] += LineSectionOffset;
				section[1] += LineSectionOffset;
				section[4] += LineSectionOffset;
			}
			LineSectionOffset = 0;
		}
	}
	return outgoing;
}

private func GetLiquidHoseStyle(string material)
{
	var style = this.LiquidHoseStyles && this.LiquidHoseStyles[material];
	if (style) return style;
	var index = Material(material);
	if (index < 0)
	{
		var liquid = GetDefinition(material);
		if (liquid) index = Material(liquid->~GetLiquidMaterial());
	}
	var color;
	if (index >= 0)
		color = GetAverageTextureColor(GetMaterialVal("TextureOverlay", "Material", index));
	color = color ?? GetAverageTextureColor(material) ?? RGB(235, 235, 235);
	return ["Liquid", color | 0xff000000];
}

private func Destruction()
{
	ClearLiquidFlow();
	if (GetActionTarget(0)) GetActionTarget(0)->~OnPipeLineRemoval();
	if (GetActionTarget(1)) GetActionTarget(1)->~OnPipeLineRemoval();
	return;
}

private func BreakMessage()
{
	var line_end = GetPipeKit();
	if (line_end) line_end->Report("$TxtPipeBroke$");
	return;
}

public func SaveScenarioObject(props)
{
	if (!inherited(props, ...)) return false;
	SaveScenarioObjectAction(props);
	// Ensure vertices are moved to the action targets to ensure the shortest path length and prevent a line break.
	if (GetActionTarget()) props->AddCall("VtxX", this, "SetVertexXY", 0, GetActionTarget()->GetX(), GetActionTarget()->GetY());
	if (GetActionTarget(1)) props->AddCall("VtxX", this, "SetVertexXY", 1, GetActionTarget(1)->GetX(), GetActionTarget(1)->GetY());
	if (pipe_kit) props->AddCall("PipeKit", this, "SetPipeKit", pipe_kit);
	if (IsAirPipe()) props->AddCall("AirPipe", this, "SetAir");
	if (this.BlockPipeCutting) props->AddSet("BlockPipeCutting", this, "BlockPipeCutting", this.BlockPipeCutting);
	return true;
}

/*-- Properties --*/

local Name = "$Name$";
local PipeMaxLength = 1200;
local BlockPipeCutting = false;
local LineTexture = "";
local LineWidth = [3, 6];
local LineReverse = false;
local LineSections;
local LineSectionOffset = 0;

// The optional second entry tints the named graphics.
local LiquidHoseStyles = {
	Water = ["Water"],
	Oil = ["Oil"],
	Lava = ["Lava"],
	DuroLava = ["Lava"]
};

local ActMap = {
	Connect = {
		Prototype = Action,
		Name = "Connect",
		Procedure = DFA_CONNECT,
		NextAction = "Connect"
	}
};
