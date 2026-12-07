static test_ball;
func Initialize()
{
    // Wait for the fully initialized landscape; no player required.
    SATestRun([
        {name="landscape and object",frame=1,run=Scenario.TestSetup},
        {name="native collision rebounds",frame=45,run=Scenario.TestBounce}
    ]);
}
func InitializePlayer(int plr)
{
    var crew=GetCrew(plr);
    crew->SetPosition(80,170);
    SetFoW(false,plr);
}
func TestSetup()
{
    SAAssert(LandscapeWidth()==480 && LandscapeHeight()==320,"map dimensions");
    SAAssert(GBackSolid(240,250),"solid earth below the floor");
    test_ball=CreateObject(TestBall,240,170,NO_OWNER);
    SAAssert(!!test_ball,"custom object created");
    test_ball->SetYDir(15);
    return true;
}
func TestBounce()
{
    SAAssert(!!test_ball,"custom object survived");
    if(!test_ball) return false;
    SAAssert(test_ball.hit_count>0,"physics called Hit on ground contact");
    SAAssert(test_ball->GetY()<200,"ball bounced above the floor");
    return true;
}
