/*--
		Override screenshot functionality
--*/

global func PlayerControl(proplist plr_ref, int ctrl, ...)
{
	if (ctrl == CON_TryScreenshot)
	{
		CustomMessage(Format("$MsgCheater$", plr_ref->GetTaggedName()));
		Sound("UI::Error", true);
		//var crew = GetCursor(plr); - used for cheating
		//if (crew) crew->Punch(crew, 50);
		return true;
	}
	return _inherited(plr_ref, ctrl, ...);
}