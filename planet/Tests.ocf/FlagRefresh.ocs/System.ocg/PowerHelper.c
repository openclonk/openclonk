#appendto Library_Flag

// If alliances overlap (A is allied with B and B with C, but A and C are hostile), the lists of
// linked flags differ. The power system does not expect that when it adds a missing network: it
// reports an error or puts flags of different networks into the new one. This is not the subject
// of this test, so only use the network for flags with the same links.
public func SetPowerHelper(object to, bool update_linked_flags, bool report_inconsistency)
{
	inherited(to, update_linked_flags && !report_inconsistency, false, ...);
	if (update_linked_flags && report_inconsistency)
		for (var flag in GetLinkedFlags())
			if (flag && HasSameLinks(flag))
				flag->SetPowerHelper(to);
}

private func HasSameLinks(object flag)
{
	var links = GetLinkedFlags(), other_links = flag->GetLinkedFlags();
	if (GetLength(links) != GetLength(other_links))
		return false;
	for (var other in links)
		if (other != flag && GetIndexOf(other_links, other) == -1)
			return false;
	return GetIndexOf(other_links, this) != -1;
}
