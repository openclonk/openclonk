// Let the players share the settlement supplies through the cabin menu.
#appendto WoodenCabin

public func IsContainer() { return true; }

protected func RejectCollect(id objid, object obj)
{
	return obj && !(obj->GetOCF() & OCF_Collectible);
}
