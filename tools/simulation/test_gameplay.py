# Distributed under the ISC license. See COPYING.
import sys
import unittest
from pathlib import Path

from benchmark_combat import measure_swing
from combat import SCENARIO, SWING_FRAMES, engine_series, prepare_floor, swing, swing_series
from gameplay import gameplay
from openclonk import ROOT, Simulation

BUILD = ROOT / 'build'


class GameplayTest(unittest.TestCase):
    def test_sword_range(self):
        hit = swing(build=BUILD)
        self.assertEqual(hit, swing(build=BUILD))
        self.assertEqual(hit['frame'], 104)
        self.assertGreater(hit['attack'][0], hit['start'][0])
        self.assertEqual(hit['distance'], 12)
        self.assertEqual((hit['before'], hit['after']), (50, 41))
        self.assertTrue(hit['alive'])
        miss = swing(48, build=BUILD)
        self.assertEqual(miss['distance'], 48)
        self.assertEqual(miss['damage'], 0)

    def test_continuous_arena(self):
        schedule = [12, 48, 12, 48]
        first = swing_series(schedule, seed=7, build=BUILD)
        self.assertEqual(first, swing_series(schedule, seed=7, build=BUILD))
        self.assertEqual(first, engine_series(schedule, seed=7, build=BUILD))
        for index, result in enumerate(first['rounds'], 1):
            self.assertEqual(result['frame'], index * SWING_FRAMES)
            self.assertEqual(result['requested_distance'], schedule[index - 1])
            self.assertEqual(result['start'], (100, 110))
            self.assertEqual(result['target'], (180, 110))
            self.assertEqual(result['before'], 50)
            self.assertEqual(result['damage'], 9 if index % 2 else 0)
            self.assertTrue(result['alive'])

    def test_series_limits(self):
        for schedule in ([], [12, 61], [12] * (100000 // SWING_FRAMES + 1)):
            for run in (swing_series, engine_series):
                with self.assertRaises(ValueError):
                    run(schedule, build=BUILD)

    def test_reload(self):
        with gameplay(SCENARIO, 42, build=BUILD, frames=2 * SWING_FRAMES) as world:
            first = measure_swing(world, 12, grouped=False)
            world.reload()
            self.assertEqual(world.frame, 0)
            self.assertEqual(world.remaining, SWING_FRAMES)
            second = measure_swing(world, 12, grouped=True)
            self.assertEqual(second['outcome'], first['outcome'])
            self.assertEqual(second['eval_calls'], first['eval_calls'])
            self.assertEqual(second['step_calls'], first['step_calls'])
            self.assertLess(second['eval_round_trips'], first['eval_round_trips'])
            with self.assertRaises(ValueError):
                world.step()

    def test_grouped_scripts(self):
        with gameplay(SCENARIO, build=BUILD, frames=1) as world:
            self.assertEqual(world.scripts('1', 'true', 'nil', '"hello"'), (1, True, None, 'hello'))
            self.assertEqual(world.frame, 0)
            with self.assertRaises(ValueError):
                world.scripts('1', '')
            with self.assertRaisesRegex(RuntimeError, 'Script 2'):
                world.scripts('1', 'MissingCombatProbe()', '3')
            world.step()
            self.assertEqual(world.scripts('2', '1'), (2, 1))
        with self.assertRaises(RuntimeError):
            world.scripts('1')

    def test_inventory_and_limits(self):
        with gameplay('Tests.ocf/Minimal.ocs', build=BUILD, frames=44) as world:
            with self.assertRaises(RuntimeError):
                Simulation('Tests.ocf/LocalDefsOnly.ocs', build=BUILD)
            with self.assertRaises(ValueError):
                world.step(45)
            world.step()
            other = world.join('Second')
            actor = world.crew(other)
            self.assertTrue(world.script(f'Object({actor})->GetID() == Clonk'))
            prepare_floor(world)
            world.script(f'Object({actor})->SetPosition(100, 105)')
            items = {}
            for name in ('Shovel', 'GoldBar'):
                self.assertFalse(world.has_item(actor, name))
                items[name] = world.give(actor, name)
                self.assertTrue(world.has_item(actor, name))
                self.assertFalse(world.use(world.crew(world.user()), items[name], 1, 0))
            world.step(20)
            self.assertTrue(world.script('GBackSolid(100, 121)'))
            self.assertTrue(world.use(actor, items['Shovel'], 0, 20, phase='start'))
            world.step(20)
            self.assertTrue(world.use(actor, items['Shovel'], 0, 20, phase='stop'))
            self.assertFalse(world.script('GBackSolid(100, 121)'))
            self.assertTrue(world.has_item(actor, 'GoldBar'))
            with self.assertRaises(ValueError):
                world.step()
            self.assertNotIn('ERROR:', world.log)
        with self.assertRaises(RuntimeError):
            world.energy(actor)

    def test_movement(self):
        with gameplay('Tests.ocf/Movement.ocs', build=BUILD, frames=5000) as world:
            world.step(5000)
            self.assertIn('All tests passed!', world.log)
            self.assertNotIn('ERROR:', world.log)


if __name__ == '__main__':
    if len(sys.argv) > 1:
        BUILD = Path(sys.argv.pop(1))
    unittest.main(failfast=True)
