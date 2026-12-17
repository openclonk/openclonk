# Distributed under the ISC license. See COPYING.
import sys
import unittest
from pathlib import Path

from benchmark_combat import measure_swing
from combat import SCENARIO, SWING_FRAMES, engine_series, swing, swing_series
from gameplay import gameplay
from openclonk import ROOT

BUILD = ROOT / 'build'


class CombatExampleTest(unittest.TestCase):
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

    def test_grouping_across_reload(self):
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


if __name__ == '__main__':
    if len(sys.argv) > 1:
        BUILD = Path(sys.argv.pop(1))
    unittest.main(failfast=True)
