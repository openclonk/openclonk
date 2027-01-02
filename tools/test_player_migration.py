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

    def test_crew_minimum(self):
        self.assertIn('Crew = [[Wipf, 1]]', convert('[Player1]\nCrew=Wipf=0\n')[1])
        self.assertIn('Material = [[Rock, 0]]', convert('[Player1]\nMaterial=Rock=0\n')[1])

    def test_unknown_setting(self):
        with self.assertRaises(ValueError):
            convert('[Player1]\nUnrecognized=7\n')



class PackMigrationTests(unittest.TestCase):
    def setUp(self):
        import tempfile
        from pathlib import Path
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.script = self.root / 'script.c'

    def run_tool(self, *args):
        import contextlib
        import io
        from migrate_players import main
        self.errors = io.StringIO()
        with contextlib.redirect_stderr(self.errors), contextlib.redirect_stdout(io.StringIO()):
            return main([str(self.root), *args])

    def test_pack_modes_and_repeat(self):
        self.script.write_text('func InitializePlayer(int p) { SetPlrKnowledge(p, Axe); SetBaseMaterial(p, Bread, 2); }')
        settings = self.root / 'Scenario.txt'
        settings.write_text('[Head]\nTitle=Old\n[Player1]\nKnowledge=Hammer;\n')
        original = self.script.read_bytes()
        self.assertEqual(self.run_tool('--dry-run'), 0)
        self.assertEqual(self.run_tool('--check'), 1)
        self.assertEqual(original, self.script.read_bytes())
        self.assertEqual(self.run_tool('--write'), 0)
        self.assertIn('p_ref->GiveKnowledge(Axe)', self.script.read_text())
        self.assertIn('p_ref->SetBaseMaterial(Bread, 2)', self.script.read_text())
        self.assertIn('Knowledge = [Hammer]', self.script.read_text())
        self.assertNotIn('[Player1]', settings.read_text())
        converted = self.script.read_bytes()
        self.assertEqual(self.run_tool('--check'), 0)
        self.assertEqual(self.run_tool('--write'), 0)
        self.assertEqual(converted, self.script.read_bytes())

    def test_report_all_before_write(self):
        self.script.write_text('GetCrew(0, 0);')
        (self.root / 'B.c').write_text('// test\nSchedule(nil, "GetCrew(p, 0)", 1);')
        (self.root / 'C.c').write_text('SetPlrKnowledge(nil, Hammer);')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertIn('B.c:2:', self.errors.getvalue())
        self.assertIn('C.c:1:', self.errors.getvalue())
        self.assertEqual(self.script.read_text(), 'GetCrew(0, 0);')

    def test_identical_getter_spelling(self):
        self.script.write_text('func InitializePlayer(proplist player) { return crew->GetOwner() == player; }')
        self.assertEqual(self.run_tool('--check'), 0)
        self.script.write_text('return crew->GetOwner() == player;')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertNotIn('GetOwnerID', self.script.read_text())
        self.assertEqual(self.run_tool('--keep-accessors', '--check'), 0)
        self.assertEqual(self.run_tool('--legacy-accessors', '--write'), 0)
        self.assertIn('GetOwnerID', self.script.read_text())

    def test_knowledge_and_indices(self):
        self.assertEqual(finish('GetCrew(0, 0)'), 'GetPlayerByIndex(0)->GetCrew(0)')
        self.assertEqual(finish('GetPlayerName(1)'), 'GetPlayerByIndex(1)->GetName()')
        self.assertEqual(finish('GetPlrKnowledge(p, nil, i++, cat)'), 'GetPlayer(p)->GetKnowledge(i++, cat)')
        self.assertEqual(finish('GetPlrKnowledge(p, Axe)'), 'GetPlayer(p)->HasKnowledge(Axe)')
        self.assertEqual(finish('SetPlrKnowledge(p, Axe, true)'), 'GetPlayer(p)->RemoveKnowledge(Axe)')
        self.assertEqual(finish('SetPlrKnowledge(p, Axe, flag)'), 'SetPlrKnowledge(p, Axe, flag)')

    def test_preserve_string_and_comment_arguments(self):
        self.assertEqual(finish('SetPlrExtraData(p, "key", value)'), 'GetPlayer(p)->SetExtraData("key", value)')
        self.assertEqual(finish('GetCrew(0, /* first */ 0)'), 'GetPlayerByIndex(0)->GetCrew(/* first */ 0)')
        self.assertEqual(finish('GetCrew(1, 0)', indices=False), 'GetPlayer(1)->GetCrew(0)')

    def test_callback_forwarding(self):
        self.script.write_text('func InitializePlayer(int p) {}\nfunc Other() { InitializePlayer(0); }')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertIn('script.c:2: review direct call', self.errors.getvalue())

    def test_repaired_broadcast_and_stored_references(self):
        old = 'func InitializePlayer(int p) { SetWealth(p, 5); }\n'
        for modern in ('for (var player in GetPlayers()) player->GiveKnowledge(Hammer);',
                       'var p = GetPlayerByIndex(0); p->DoWealth(3);',
                       'var w = o->GetOwner(); w->DoWealth(3);'):
            source = old + 'func GiveAll() { ' + modern + ' }'
            self.script.write_text(source)
            self.assertEqual(self.run_tool('--write'), 2)
            self.assertEqual(self.script.read_text(), source)
            self.script.write_text(source.replace('int p) { SetWealth(p, 5)', 'proplist p) { p->SetWealth(5)'))
            self.assertEqual(self.run_tool('--check'), 0)

    def test_goal_and_engine_callbacks(self):
        self.assertEqual(migrate('func Activate(int plr) { MessageWindow("x", GetPlayer(plr)); }'),
                         'func Activate(proplist plr_ref) { MessageWindow("x", plr_ref); }')
        for source in ('func Activate(object caller) { Use(caller); }', 'func Activate(caller) { Use(caller); }',
                       'func Activate(int from, int to) { Use(from, to); }'):
            self.assertEqual(migrate(source), source)
        self.assertIn('proplist p_ref', migrate('func IsFulfilled(int p) { return Use(p); }'))
        self.assertIn('string text, proplist p_ref', migrate('func InputCallback(string text, int p) { Use(p); }'))
        self.assertIn('int y, proplist p_ref', migrate('global func InflameLandscape(int x, int y, int p) { Use(p); }'))

    def test_untyped_callbacks(self):
        source = 'func InitializePlayer(player) { player->SetWealth(5); }'
        self.script.write_text(source)
        self.assertEqual(self.run_tool('--write'), 0)
        self.assertEqual(self.script.read_text(), source)
        self.script.write_text('func InitializePlayer(p) { Use(p); }')
        self.assertEqual(self.run_tool('--write'), 2)

    def test_ambiguous_indices(self):
        for source in ('for (var i = 0; i < GetPlayerCount(); i++) SetWealth(i, 5);',
                       'GetPlayer(0)->SetWealth(5);', 'GetOwner() == 0', '0 == c->GetOwner()',
                       'InitializePlayer(0);', 'c->SetOwner(0);', 'CreateObject(Rock, 1, 1, 0);'):
            self.script.write_text(source)
            self.assertEqual(self.run_tool('--write'), 2, source)
            self.assertEqual(self.script.read_text(), source)

    def test_converges_with_comments(self):
        settings = self.root / 'Scenario.txt'
        settings.write_text('[Head]\nTitle=A\n[Animals]\nAnimal=Fish=2\n; note\n')
        self.assertEqual(self.run_tool('--write'), 0)
        self.assertIn('; note', settings.read_text())
        self.assertNotIn('[Animals]', settings.read_text())
        self.assertEqual(self.run_tool('--check'), 0)
        settings.write_text('[Environment]\nMystery=2\n')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertIn('Mystery', self.errors.getvalue())

    def test_relaunch_callbacks_and_rule_methods(self):
        self.script.write_text("""
func RelaunchPosition(int plr, int team) { return flags[team]; }
func OnClonkLeftRelaunch(object clonk, int plr)
{
    var count = GetRelaunchRule()->GetPlayerRelaunchCount(plr);
    GetRelaunchRule()->DoPlayerRelaunchCount(plr, 1);
    SetPlayerViewLock(plr, true);
}
""")
        self.assertEqual(self.run_tool('--write'), 0)
        result = self.script.read_text()
        self.assertIn('RelaunchPosition(proplist plr_ref, proplist team_ref)', result)
        self.assertIn('team_ref.ID) ?? 0', result)
        self.assertIn('OnClonkLeftRelaunch(object clonk, proplist plr_ref)', result)
        self.assertIn('GetPlayerRelaunchCount(plr_ref)', result)
        self.assertIn('DoPlayerRelaunchCount(plr_ref, 1)', result)
        self.assertIn('plr_ref->SetViewLocked(true)', result)
        self.assertEqual(self.run_tool('--check'), 0)

    def test_script_callback_positions(self):
        for signature in ('OnClonkDeath(object clonk, int p)', 'OnClonkRecruitment(object clonk, int p)',
                          'OnClonkEnteredRelaunch(object clonk, int p)', 'OnPlayerRelaunch(int p, bool again)',
                          'Intro_JoinPlayer(int p)', 'Intro_JoinPlayer(object sequence, int p)',
                          'OnPlayerRespawn(int p, object checkpoint)', 'OnPlayerRespawn(object clonk, int p)',
                          'OnPlayerRelaunchCountChanged(int p)', 'OnPlayerActivatedRestart(int p)'):
            self.script.write_text('func ' + signature + ' { return GetPlayer(p); }')
            self.assertEqual(self.run_tool('--write'), 0, signature)
            self.assertIn(signature.replace('int p', 'proplist p_ref') + ' { return p_ref; }',
                          self.script.read_text())
            self.assertEqual(self.run_tool('--check'), 0, signature)

    def test_nullable_killer_and_inherited_callback(self):
        self.script.write_text('func OnClonkDeath(object c, int k) { Log("%d", k); return _inherited(c, k, ...); }')
        self.assertEqual(self.run_tool('--write'), 0)
        self.assertIn('var k = (k_ref && k_ref.ID) ?? NO_OWNER;', self.script.read_text())
        self.assertIn('_inherited(c, k_ref, ...)', self.script.read_text())

    def test_ambiguous_helper_requires_review(self):
        self.script.write_text('rule->DoRelaunch(p, clonk);')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertEqual(self.run_tool('--legacy-accessors', '--write'), 0)
        self.assertIn('DoRelaunch(GetPlayer(p), clonk)', self.script.read_text())
        self.assertEqual(self.run_tool('--check'), 0)

    def test_old_script_dispatch_needs_review(self):
        self.script.write_text('GameCallEx("OnClonkDeath", this, killer);')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertIn('review arguments passed to OnClonkDeath', self.errors.getvalue())

    def test_mixed_version(self):
        self.script.write_text('func InitializePlayer(proplist player) { SetWealth(player, 5); }')
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertNotIn('GetPlayer(player)', self.script.read_text())

    def test_zero_position_in_modern_code(self):
        for old in ('rock->SetOwner(0);', 'CreateObject(Rock, 5, 5, 0);', 'if (rock->GetOwnerID() == 0) return;'):
            self.script.write_text('func InitializePlayer(proplist player) { ' + old + ' }')
            self.assertEqual(self.run_tool('--check'), 2, old)
            self.assertIn('review literal player position', self.errors.getvalue())
        self.script.write_text('func InitializePlayer(proplist player) { CreateObject(Rock, 0, 0, NO_OWNER)->SetOwner(1); }')
        self.assertEqual(self.run_tool('--check'), 0)

    def test_section_settings_need_review(self):
        section = self.root / 'SectCave.ocg'
        section.mkdir()
        settings = '[Environment]\nObjects=Rock=1\n'
        (section / 'Scenario.txt').write_text(settings)
        self.assertEqual(self.run_tool('--write'), 2)
        self.assertIn('scenario sections cannot run', self.errors.getvalue())
        self.assertEqual((section / 'Scenario.txt').read_text(), settings)
        self.assertFalse((section / 'Script.c').exists())


class EngineCallTests(unittest.TestCase):
    def test_required_functions_exist(self):
        """Calls by name without ~ must reach a function, or menu actions silently do nothing."""
        import re
        from pathlib import Path
        root = Path(__file__).resolve().parents[1]
        code = '\n'.join(p.read_text(encoding='utf-8', errors='replace') for p in sorted((root / 'src').rglob('*.cpp')))
        scripts = '\n'.join(p.read_text(encoding='utf-8', errors='replace') for p in sorted((root / 'planet').rglob('*.c')))
        defined = set(re.findall(r'\bF\((\w+)\)', code)) | set(re.findall(r'AddFunc\(\w+, "(\w+)"', code))
        defined |= set(re.findall(r'\bfunc (\w+)\s*\(', scripts)) | set(re.findall(r'\b(\w+)\s*=\s*func\b', scripts))
        called = set(re.findall(r'(?:->|\.)Call\("(\w+)"', code))
        called.discard('Main')  # defined by the script passed to the standalone interpreter
        self.assertIn('SetTeam', called)
        self.assertEqual(called - defined, set())


if __name__ == '__main__':
    unittest.main()
