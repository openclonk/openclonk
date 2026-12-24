/*--
		Override screenshot functionality
--*/

global func PlayerControl(proplist plr_ref, int ctrl, ...)
{
	var plr = (plr_ref && plr_ref.ID) ?? NO_OWNER;
	if (ctrl == CON_TryScreenshot)
	{
		CustomMessage(Format("$MsgCheater$", GetPlayer(plr)->GetTaggedName()));
		Sound("UI::Error", true);
		//var crew = GetCursor(plr); - used for cheating
		//if (crew) crew->Punch(crew, 50);
		return true;
	}
	return _inherited(plr_ref, ctrl, ...);
}