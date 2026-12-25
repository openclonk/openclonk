"""Run with python3 tools/test_player_migration.py."""
import unittest

from migrate_player_callbacks import migrate, finish
from migrate_scenario_starts import convert


class MigrationTests(unittest.TestCase):
    def test_lifecycle(self):
        source = '''func InitializePlayer(int plr, int x, int y, object base, int team)
{
    // GetPlayer(plr) and GetOwner()
    Log("GetPlayerByIndex(0) and }");
    var nested = { Crew = GetPlayer(plr)->GetCrew(0) };
    if (nested.Crew->GetOwner() == plr) awards[team]++;
    return _inherited(plr, x, y, base, team, ...);
}'''
        result = migrate(source)
        self.assertIn('InitializePlayer(proplist plr_ref, int x, int y, proplist team_ref)', result)
        self.assertIn('// GetPlayer(plr) and GetOwner()', result)
        self.assertIn('Log("GetPlayerByIndex(0) and }")', result)
        self.assertIn('Crew = plr_ref->GetCrew(0)', result)
        self.assertIn('nested.Crew->GetOwnerID() == plr', result)
        self.assertIn('_inherited(plr_ref, x, y, team_ref, ...)', result)
        self.assertEqual(migrate(result), result)

    def test_used_base_requires_review(self):
        with self.assertRaises(ValueError):
            migrate('func InitializePlayer(int p, x, y, object base) { base->RemoveObject(); }')

    def test_global_methods(self):
        code = 'SetWealth(GetOwnerID(), 1); DoScoreboardShow(1, plr + 1); GetPlayerID(plr);'
        result = finish(code)
        self.assertEqual(result, 'GetOwner()->SetWealth(1); DoScoreboardShow(1, plr); ((GetPlayer(plr) && GetPlayer(plr).ID) ?? 0);')
        self.assertEqual(finish(result), result)
        self.assertEqual(finish('Log("GetWealth(plr)");'), 'Log("GetWealth(plr)");')

    def test_ambiguous_base(self):
        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            migrate('func InitializePlayer(int p, x, y, b, int team) {}')

        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            migrate('func InitializePlayer(int p, x, y, building) { building->Foo(); }')

    def test_missing_player_index(self):
        self.assertEqual(finish('list[GetPlayerID(plr)]++;'),
                         'list[((GetPlayer(plr) && GetPlayer(plr).ID) ?? 0)]++;')

        with self.assertRaisesRegex(ValueError, "indexing arrays"):
            finish('list[GetPlayerID(GetOwnerID())]++;')

    def test_owner_scoreboard(self):
        from check_legacy_calls import references
        old = 'DoScoreboardShow(1, GetOwnerID() + 1)'
        self.assertTrue(list(references(old, set())))
        self.assertEqual(finish(old), 'DoScoreboardShow(1, GetOwnerID())')
        with self.assertRaisesRegex(ValueError, 'unconverted'):
            finish('DoScoreboardShow(1, Lookup(a, b) + 1)')

    def test_scoreboard_boundaries(self):
        self.assertEqual(finish('DoScoreboardShow(f(a,b), 1 + plr)'), 'DoScoreboardShow(f(a,b), plr)')
        for source in ('if (DoScoreboardShow(1, p)) x = f(y + 1);',
                       'DoScoreboardShow(1, GetPlayerByIndex(i + 1))'):
            self.assertEqual(finish(source), source)

    def test_removed_wrappers(self):
        self.assertEqual(finish('GetPlayerZoomLimits(plr).MinHeight'), 'GetPlayer(plr).ZoomLimit_MinHeight')
        self.assertEqual(finish('GetPlayerTeam(plr)'), 'GetPlayer(plr)->GetTeamID()')
        self.assertEqual(finish('GetTeamColor(team)'), 'GetTeamByID(team).Color')
        self.assertEqual(finish('GetPlayerName(plr)'), 'GetPlayer(plr)->GetName()')
        self.assertEqual(finish('SetFoW(true, plr)'), 'GetPlayer(plr)->SetFoW(true)')
        self.assertEqual(finish('target->GetTeamColor(team)'), 'target->GetTeamColor(team)')

    def test_callback_uses_reference(self):
        old = 'func InitializePlayer(int plr) { SetWealth(plr, 5); GetCrew(plr, 0); }'
        new = finish(migrate(old))
        self.assertIn('plr_ref->SetWealth(5)', new)
        self.assertIn('plr_ref->GetCrew(0)', new)
        self.assertNotIn('var plr =', new)

    def test_nullable_owners(self):
        result = migrate('func OnOwnerChanged(int owner, int old) { SetOwner(owner); }')
        self.assertIn('proplist owner_ref, proplist old_ref', result)
        self.assertIn('?? NO_OWNER', result)

    def test_damage(self):
        for signature in ('func Damage(int change, int cause, int who)',
                          'Damage = func(int change, int cause, int who)',
                          'func FxTestDamage(object obj, proplist fx, int dmg, int cause, int who)'):
            result = migrate(signature + ' { return GetPlayer(who); }')
            self.assertIn('proplist who_ref)', result)
            self.assertIn('return who_ref;', result)
            self.assertEqual(migrate(result), result)

    def test_non_player_team(self):
        self.assertEqual(migrate('flag->GetTeam()'), 'flag->GetTeam()')
        self.assertEqual(migrate('GetPlayer(plr)->GetTeam()'), 'GetPlayer(plr)->GetTeamID()')

    def test_distinct_loadouts(self):
        text, script = convert('[Head]\nTitle=Test\n[Player1]\nCrew=Clonk=2\nKnowledge=Axe=1;CustomPlan=1;\n'
                               '[Player2]\nCrew=Clonk=1\n[Landscape]\nMapZoom=8\n')
        self.assertEqual(text, '[Head]\nTitle=Test\n[Landscape]\nMapZoom=8\n')
        self.assertIn('PlayerStarts = [PlayerStart1, nil, nil, nil]', script)
        self.assertIn('Crew = [[Clonk, 2]]', script)
        self.assertIn('Knowledge = [Axe, CustomPlan]', script)

    def test_placement(self):
        text, script = convert('[Landscape]\nInEarth=Rock=2;Loam=1\nInEarthLevel=60\n[Animals]\nNest=Rock=4\n')
        self.assertIn('[Rock, Rock, Loam]', script)
        self.assertIn('5000 * 60 / 100', script)
        self.assertIn('i < 4; ++i) PlaceInEarth(Rock)', script)
        self.assertNotIn('Nest', text)

    def test_unknown_setting(self):
        with self.assertRaises(ValueError):
            convert('[Player1]\nUnrecognized=7\n')


if __name__ == '__main__':
    unittest.main()
