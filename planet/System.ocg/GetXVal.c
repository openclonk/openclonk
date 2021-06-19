/**
	GetXVal.c
	Some functions which request information from the GetXVal family.
	Attention: These functions directly access internal values of the engine.
	The usage might, under certain circumstances, lead to desynchronisation in
	either network games or save games. The most dangerous functions are marked
	with //(!).
	These functions are also very slow. Values should be cached if possible.

	@author 
*/

// documented in /docs/sdk/script/fn
global func GetActMapVal(string entry, string action, id def, int num)
{
	if (!def)
		def = GetID();
	if (entry == "Facet")
		entry = ["X", "Y", "Wdt", "Hgt", "OffX", "OffY"][num];
	return GetProperty(entry, GetProperty(action, def));
}

// GetDefCoreVal
global func GetDefCategory()    { return GetDefCoreVal("Category", "DefCore"); }
global func GetDefOffset(nr)   { return GetDefCoreVal("Offset", "DefCore", nr); }
global func GetDefValue()       { return GetDefCoreVal("Value", "DefCore"); }
global func GetDefMass()        { return GetDefCoreVal("Mass", "DefCore"); }
global func GetDefComponents(nr) { return GetDefCoreVal("Components", "DefCore", nr); }
global func GetDefCollection(nr) { return GetDefCoreVal("Collection", "DefCore", nr); }
global func GetDefColorByOwner(){ return GetDefCoreVal("ColorByOwner", "DefCore"); }
global func GetDefLine()        { return GetDefCoreVal("Line", "DefCore"); }
global func GetDefCrewMember()  { return GetDefCoreVal("CrewMember", "DefCore"); }
global func GetDefConstruction(){ return GetDefCoreVal("Construction", "DefCore"); }
global func GetDefGrabPutGet()  { return GetDefCoreVal("GrabPutGet", "DefCore"); }
global func GetDefRotate()      { return GetDefCoreVal("Rotate", "DefCore"); }
global func GetDefFloat()       { return GetDefCoreVal("Float", "DefCore"); }
global func GetDefHorizontalFix() { return GetDefCoreVal("HorizontalFix", "DefCore"); }
global func GetDefLiftTop()     { return GetDefCoreVal("LiftTop", "DefCore"); }
global func GetDefUprightAttach() { return GetDefCoreVal("UprightAttach", "DefCore"); }
global func GetDefStretchGrowth() { return GetDefCoreVal("StretchGrowth", "DefCore"); }
global func GetDefIncompleteActivity()  { return GetDefCoreVal("IncompleteActivity", "DefCore"); }
global func GetDefOversize()    { return GetDefCoreVal("Oversize", "DefCore"); }
global func GetDefFragile()     { return GetDefCoreVal("Fragile", "DefCore"); }
global func GetDefProjectile()  { return GetDefCoreVal("Projectile", "DefCore"); }
global func GetDefNoPushEnter() { return GetDefCoreVal("NoPushEnter", "DefCore"); }
global func GetDefVehicleControl()  { return GetDefCoreVal("VehicleControl", "DefCore"); }
global func GetDefNoMassFromContents() { return GetDefCoreVal("NoMassFromContents", "DefCore"); }
global func GetDefClosedContainer() { return GetDefCoreVal("ClosedContainer", "DefCore"); }
global func GetDefSilentCommands() { return GetDefCoreVal("SilentCommands", "DefCore"); }
global func GetDefTemporaryCrew() { return GetDefCoreVal("TemporaryCrew", "DefCore"); }
global func GetDefNoBreath()    { return GetDefCoreVal("NoBreath", "DefCore"); }
global func GetDefConSizeOff()  { return GetDefCoreVal("ConSizeOff", "DefCore"); }

// GetObjectVal
global func GetObjOwnMass()    { return GetObjectVal("OwnMass", nil); }
global func GetObjFixX()       { return GetObjectVal("FixX", nil); }
global func GetObjFixY()       { return GetObjectVal("FixY", nil); }
global func GetObjWidth()      { return GetObjectVal("Width", nil); }
global func GetObjHeight()     { return GetObjectVal("Height", nil); }
global func GetObjMobile()     { return GetObjectVal("Mobile", nil); }
global func GetObjOnFire()     { return GetObjectVal("OnFire", nil); }
global func GetObjInLiquid()   { return GetObjectVal("InLiquid", nil); }
global func GetObjEntranceStatus() { return GetObjectVal("EntranceStatus", nil); }
global func GetObjPhysicalTemporary() { return GetObjectVal("PhysicalTemporary", nil); }
global func GetObjNeedEnergy() { return GetObjectVal("NeedEnergy", nil); }
global func GetObjActionTime() { return GetObjectVal("ActionTime", nil); }
global func GetObjActionData() { return GetObjectVal("ActionData", nil); }
global func GetObjPhaseDelay() { return GetObjectVal("PhaseDelay", nil); }
global func GetObjActionTarget1() { return GetObjectVal("ActionTarget1", nil); }
global func GetObjActionTarget2() { return GetObjectVal("ActionTarget2", nil); }
global func GetObjPlrViewRange() { return GetObjectVal("PlrViewRange", nil); }

// GetPlayerVal and GetPlayerInfoCoreVal accept a player or its round ID.
global func GetPlrClientNr(player)   { return GetPlayerVal("AtClient", nil, player); }
global func GetPlrClientName(player) { return GetPlayerVal("AtClientName", nil, player); }
global func GetPlrViewX(player)      { return GetPlayerVal("ViewX", nil, player); } //(!)
global func GetPlrViewY(player)      { return GetPlayerVal("ViewY", nil, player); } //(!)
global func GetPlrFogOfWar(player)   { return GetPlayerVal("FogOfWar", nil, player); } //(!)
global func GetPlrWealth(player)     { return GetPlayer(player) && GetPlayer(player)->GetWealth(); }
global func GetPlrPoints(player)     { return GetPlayerVal("Points", nil, player); }
global func GetPlrValue(player)      { return GetPlayerVal("Value", nil, player); }
global func GetPlrInitialValue(player) { return GetPlayerVal("InitialValue", nil, player); }
global func GetPlrValueGain(player)  { return GetPlayerVal("ValueGain", nil, player); }
global func GetPlrObjectsOwned(player) { return GetPlayerVal("ObjectsOwned", nil, player); }

// GetScenarioVal
global func GetScenTitle()     { return GetScenarioVal("Title", "Head"); } //(!)
global func GetScenVersion()   { return GetScenarioVal("Version", "Head"); } //(!)
global func GetScenMaxPlayer() { return GetScenarioVal("MaxPlayer", "Head"); }//(!)
global func GetScenSaveGame()  { return GetScenarioVal("SaveGame", "Head"); } //(!)
global func GetScenReplay()    { return GetScenarioVal("Replay", "Head"); } //(!)
global func GetScenFilm()      { return GetScenarioVal("Film", "Head"); } //(!)
global func GetScenMissionAccess() { return GetScenarioVal("MissionAccess", "Head"); } //(!)
global func GetScenNetworkGame() { return GetScenarioVal("NetworkGame", "Head"); } //(!)
global func GetScenNetworkClients() { return GetScenarioVal("StartupPlayerCount", "Head"); } //(!)
global func GetScenBottomOpen() { return GetScenarioVal("BottomOpen", "Landscape"); }
global func GetScenTopOpen()   { return GetScenarioVal("TopOpen", "Landscape"); }
global func GetScenLeftOpen()  { return GetScenarioVal("LeftOpen", "Landscape"); }
global func GetScenRightOpen() { return GetScenarioVal("RightOpen", "Landscape"); }
global func GetScenMapWidth()  { return GetScenarioVal("MapWidth", "Landscape"); } //(!)
global func GetScenMapHeight() { return GetScenarioVal("MapHeight", "Landscape"); } //(!)
global func GetScenMapZoom()   { return GetScenarioVal("MapZoom", "Landscape"); } //(!)
global func GetScenClimate()   { return GetScenarioVal("Climate", "Weather"); }
global func GetScenYearSpeed() { return GetScenarioVal("YearSpeed", "Weather"); }
global func GetScenWind()      { return GetScenarioVal("Wind", "Weather"); }

// GetObjectInfoCoreVal
global func GetObjCoreName()      { return GetObjectInfoCoreVal("Name", "ObjectInfo"); }
global func GetObjCoreDeathMessage() { return GetObjectInfoCoreVal("DeathMessage", "ObjectInfo"); }
global func GetObjCoreRank()      { return GetObjectInfoCoreVal("Rank", "ObjectInfo"); }
global func GetObjCoreRankName()  { return GetObjectInfoCoreVal("RankName", "ObjectInfo"); }
global func GetObjCoreTypeName()  { return GetObjectInfoCoreVal("TypeName", "ObjectInfo"); }
global func GetObjCoreParticipation() { return GetObjectInfoCoreVal("Participation", "ObjectInfo"); }
global func GetObjCoreExperience() { return GetObjectInfoCoreVal("Experience", "ObjectInfo"); }
global func GetObjCoreRounds()    { return GetObjectInfoCoreVal("Rounds", "ObjectInfo"); }
global func GetObjCoreDeathCount() { return GetObjectInfoCoreVal("DeathCount", "ObjectInfo"); }
global func GetObjCoreBirthday()  { return GetObjectInfoCoreVal("Birthday", "ObjectInfo"); }
global func GetObjCoreTotalPlayingTime() { return GetObjectInfoCoreVal("TotalPlayingTime", "ObjectInfo"); }
global func GetAge()              { return GetObjectInfoCoreVal("Age", "ObjectInfo"); }

// GetPlayerInfoCoreVal
global func GetPlrCoreName(player)      { return GetPlayerInfoCoreVal("Name", "Player", player); }
global func GetPlrCoreComment(player)   { return GetPlayerInfoCoreVal("Comment", "Player", player); }
global func GetPlrCoreRank(player)      { return GetPlayerInfoCoreVal("Rank", "Player", player); }
global func GetPlrCoreRankName(player)  { return GetPlayerInfoCoreVal("RankName", "Player", player); }
global func GetPlrCoreScore(player)     { return GetPlayerInfoCoreVal("Score", "Player", player); }
global func GetPlrCoreRounds(player)    { return GetPlayerInfoCoreVal("Rounds", "Player", player); }
global func GetPlrCoreRoundsLost(player) { return GetPlayerInfoCoreVal("RoundsLost", "Player", player); }
global func GetPlrCoreTotalPlayingTime(player) { return GetPlayerInfoCoreVal("TotalPlayingTime", "Player", player); }
global func GetPlrCoreColor(player)     { return GetPlayerInfoCoreVal("Color", "Preferences", player); }
global func GetPlrCoreControl(player)   { return GetPlayerInfoCoreVal("Control", "Preferences", player); }
global func GetPlrCorePosition(player)  { return GetPlayerInfoCoreVal("Position", "Preferences", player); }
global func GetPlrCoreJumpAndRunControl(player)    { return GetPlayerInfoCoreVal("AutoStopControl", "Preferences", player); }
global func GetPlrLRTitle(player)       { return GetPlayerInfoCoreVal("Title", "LastRound", player); }
global func GetPlrLRDate(player)        { return GetPlayerInfoCoreVal("Date", "LastRound", player); }
global func GetPlrLRDuration(player)    { return GetPlayerInfoCoreVal("Duration", "LastRound", player); }
global func GetPlrLRWon(player)         { return GetPlayerInfoCoreVal("Won", "LastRound", player); }
global func GetPlrLRScore(player)       { return GetPlayerInfoCoreVal("Score", "LastRound", player); }
global func GetPlrLRFinalScore(player)  { return GetPlayerInfoCoreVal("FinalScore", "LastRound", player); }
global func GetPlrLRTotalScore(player)  { return GetPlayerInfoCoreVal("TotalScore", "LastRound", player); }
global func GetPlrLRBonus(player)       { return GetPlayerInfoCoreVal("Bonus", "LastRound", player); }
global func GetPlrLRLevel(player)       { return GetPlayerInfoCoreVal("Level", "LastRound", player); }
