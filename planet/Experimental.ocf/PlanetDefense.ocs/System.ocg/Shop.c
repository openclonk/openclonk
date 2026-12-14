#appendto Homebase

// Keep the Windmill menu and upgrades. Castle purchases never sell the held item.
public func OnBuySelection(int index)
{
	var entry = base_material[index];
	if (!entry) return false;
	if (entry.tech) return _inherited(index, ...);
	var plr = GetOwner();
	if (GetWealth(plr) < entry.cost || !GameCall("BuyDefenseItem", plr, entry.item))
	{
		PlayerMessage(plr, "$Unavailable$");
		return false;
	}
	DoWealth(plr, -entry.cost);
	Sound("UI::Cash", true, nil, plr);
	return true;
}
