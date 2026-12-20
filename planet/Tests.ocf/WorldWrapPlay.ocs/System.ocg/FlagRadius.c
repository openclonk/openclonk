#appendto Library_Flag

// Keep every regular marker and fill the gaps using the same placement
// and overlap checks. The normal spacing need not be divisible by two.
local regular_step;

public func GetFlagMarkerAngleStep()
{
	regular_step = _inherited(...);
	if (regular_step % 2) return 1;
	return 2;
}

public func RedrawFlagRadius()
{
	_inherited(...);
	var step = GetFlagMarkerAngleStep();
	for (var i = 0; i < GetLength(lib_flag.range_markers); ++i)
	{
		var marker = lib_flag.range_markers[i];
		if (marker) marker->SetDebugMarker((i * step) % regular_step != 0);
	}
}
