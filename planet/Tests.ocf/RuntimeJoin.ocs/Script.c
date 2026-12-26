/* Waits for clients that join the running network game, see tools/ci_join.py. */

static const JOINERS = 2;
static joined;

func Initialize()
{
	ScheduleCall(nil, Scenario.WaitForClients, 50);
}

func WaitForClients()
{
	joined = 0;
	Log("RuntimeJoin: waiting for clients");
}

func InitializePlayer(int player)
{
	// The players keep their clonks, because these react when the game is synchronized.
	if (joined != nil && ++joined == JOINERS)
	{
		Log("RuntimeJoin: all clients joined at frame %d", FrameCounter());
		SetGameSpeed(200);
	}
}
