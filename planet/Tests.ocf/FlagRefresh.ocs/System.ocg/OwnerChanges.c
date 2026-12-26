#appendto Library_Ownable

// Records the order of ownership changes.
public func OnOwnerChanged(int new_owner, int old_owner)
{
	if (!this->~IsFlagpole() && test_owner_changes)
	{
		PushBack(test_owner_changes, GetIndexOf(test_structures, this));
		PushBack(test_owner_changes, GetIndexOf(test_owners, new_owner));
	}
	return _inherited(new_owner, old_owner, ...);
}

