// Small, frame-scheduled behavior cases. Every run function must return true.
static sa_test_failures;
global func SAAssert(bool condition, string message)
{
    if (!condition)
    {
        ++sa_test_failures;
        Log("SA_TEST_FAIL: %s",message);
    }
    return condition;
}
global func SATestRun(array cases)
{
    if(!cases || !GetLength(cases) || GetEffect("AuthoringTests",nil))
    {
        Log("SA_SUITE_FAIL: missing cases or another suite is active");
        return false;
    }
    var previous=0;
    for(var test in cases)
    {
        if(!test || !test.name || !test.run || test.frame<=previous)
        {
            Log("SA_SUITE_FAIL: cases need names, run functions and increasing positive frames");
            return false;
        }
        previous=test.frame;
    }
    sa_test_failures=0;
    var fx=AddEffect("AuthoringTests",nil,100,1);
    fx.cases=cases;fx.next=0;
    Log("SA_SUITE_START: %d cases",GetLength(cases));
}
global func FxAuthoringTestsTimer(object target, proplist fx, int time)
{
    while (fx.next<GetLength(fx.cases))
    {
        var test=fx.cases[fx.next];
        if(time<test.frame) return FX_OK;
        var before=sa_test_failures;
        SAAssert(Call(test.run)==true,Format("%s must return true",test.name));
        if(test.cleanup) Call(test.cleanup);
        if(sa_test_failures==before) Log("SA_TEST_PASS: %s",test.name);
        ++fx.next;
    }
    if(sa_test_failures) Log("SA_SUITE_FAIL: %d assertions",sa_test_failures);
    else Log("SA_SUITE_PASS");
    return FX_Execute_Kill;
}
