/**
	Plane part Library
	* Damage
	
	@author Sven2
*/

public func Damage(int change, int cause, proplist cause_plr_ref)
{
	// Only do stuff if the object has the HitPoints property.
	if (this && this.HitPoints != nil)
		if (GetDamage() >= this.HitPoints)
		{		
			// Destruction callback is made by the engine.
			return RemoveObject();
		}
	return _inherited(change, cause, cause_plr_ref, ...);
}