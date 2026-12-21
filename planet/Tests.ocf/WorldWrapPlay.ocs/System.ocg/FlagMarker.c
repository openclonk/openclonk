#appendto Library_Flag_Marker

local debug_marker;

public func SetDebugMarker(bool small)
{
	debug_marker = small;
	var scale = 1000;
	if (small) scale = 400;
	SetObjDrawTransform(scale, 0, 0, 0, scale, 0);
}

protected func FxFadeInTimer(object target, proplist effect, int time)
{
	var result = _inherited(target, effect, time, ...);
	if (debug_marker) SetObjAlpha(fade / 2);
	return result;
}

protected func FxFadeOutTimer(object target, proplist effect, int time)
{
	var result = _inherited(target, effect, time, ...);
	if (debug_marker) SetObjAlpha(fade / 2);
	return result;
}
