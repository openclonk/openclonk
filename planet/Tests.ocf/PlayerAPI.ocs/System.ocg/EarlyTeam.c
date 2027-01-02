#appendto Clonk

// Access the team before saved statics are loaded. The same team must
// expose the restored Data table when the game resumes.
func Definition(proplist def)
{
	var team = GetTeamByIndex(0);
	if (team)
	{
		team.Data.BeforeLoad = true;
		Log("PlayerAPI: early team access");
	}
	return _inherited(def, ...);
}
