// The first run always redraws all flags, as if nothing was known about the last redraw.
global func RedrawAllFlagRadiuses()
{
	if (test_run == 0)
		return _inherited();
	return _inherited(...);
}
