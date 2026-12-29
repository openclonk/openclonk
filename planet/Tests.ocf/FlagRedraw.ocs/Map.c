#include Library_Map

protected func InitializeMap(proplist map)
{
	// Only sky: nothing should touch the flags.
	map->Resize(160, 80);
	return true;
}
