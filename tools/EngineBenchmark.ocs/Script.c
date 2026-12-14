// Fixed workloads. Wall time is only logged and never controls the work.
func Initialize()
{
	var start = GetTime(), sum = 0;
	for (var i = 0; i < 250000; ++i)
		sum = (sum + i) % 65521;
	Log("EngineBenchmark: script ms=%d result=%d", GetTime() - start, sum);

	start = GetTime();
	for (var i = 0; i < 100; ++i)
	{
		DrawMaterialQuad("Earth", 0, 0, 320, 0, 320, 200, 0, 200);
		ClearFreeRect(0, 0, 320, 200);
	}
	Log("EngineBenchmark: terrain ms=%d", GetTime() - start);

	var rocks = [];
	for (var i = 0; i < 2000; ++i)
		PushBack(rocks, CreateObject(Rock, 10 + i % 50 * 6, 10 + i / 50 * 5));

	start = GetTime();
	var hits = 0;
	for (var i = 0; i < 10000; ++i)
		hits += ObjectCount(Find_ID(Rock), Find_Distance(20, i % 300, i % 200));
	Log("EngineBenchmark: queries ms=%d hits=%d", GetTime() - start, hits);

	// Synchronous removal and reference invalidation, excluding deferred frees.
	start = GetTime();
	for (var rock in rocks)
		rock->RemoveObject();
	Log("EngineBenchmark: removal ms=%d remaining=%d", GetTime() - start, ObjectCount(Find_ID(Rock)));
}
