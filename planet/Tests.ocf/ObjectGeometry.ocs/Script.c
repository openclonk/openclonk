// Compare live geometry with the original serialized values.
func CheckShape(object obj)
{
	var x = obj->GetObjectVal("Offset", nil, 0) ?? obj->GetDefCoreVal("Offset", nil, 0);
	var y = obj->GetObjectVal("Offset", nil, 1) ?? obj->GetDefCoreVal("Offset", nil, 1);
	var w = obj->GetObjectVal("Width"), h = obj->GetObjectVal("Height");
	if (obj->GetLeft() != x || obj->GetRight() != x + w || obj->GetTop() != y || obj->GetBottom() != y + h)
		FatalError("Incorrect relative bounds");
	if (obj->GetObjWidth() != w || obj->GetObjHeight() != h)
		FatalError("Incorrect object dimensions");
	var shape = obj->GetShape();
	if (GetLength(shape) != 4 || shape[0] != x || shape[1] != y || shape[2] != w || shape[3] != h)
		FatalError("Incorrect shape");
}

func Initialize()
{
	// Fx_Light defines neither Offset nor Entrance.
	var light = CreateObject(Fx_Light, 50, 50);
	if (!DeepEqual(light->GetShape(), [0, 0, 1, 1]) || !DeepEqual(Fx_Light->GetEntranceRectangle(), [0, 0, 0, 0]))
		FatalError("Incorrect default geometry");
	var rock = CreateObject(Rock, 100, 100);
	CheckShape(rock);
	rock->SetR(45);
	CheckShape(rock);
	rock->SetShape(-3, 0, 17, 23);
	CheckShape(rock);
	rock->SetShape(0, -8, 0, 0);
	CheckShape(rock);
	var cabin = CreateObject(WoodenCabin, 150, 100);
	var entrance = cabin->GetEntranceRectangle();
	var def_entrance = WoodenCabin->GetEntranceRectangle();
	for (var i = 0; i < 4; ++i)
		if (entrance[i] != WoodenCabin->GetDefCoreVal("Entrance", "DefCore", i) || entrance[i] != def_entrance[i])
			FatalError("Incorrect entrance rectangle");
	Log("Object geometry passed");
}
