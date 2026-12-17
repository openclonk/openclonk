# Distributed under the ISC license. See COPYING.
import sys
import tempfile
import unittest
from pathlib import Path

from openclonk import ROOT, Simulation

BUILD = ROOT / 'build'


class SimulationTest(unittest.TestCase):
    def test_crew_replay(self):
        with Simulation('Experimental.ocf/OCTier.ocs', 42, build=BUILD, frames=180) as world:
            player = world.join('Blue')
            crew = world.crew(player)
            start = world.position(crew)
            passenger = world.spawn('OCTier', 50, 50, player)
            self.assertTrue(world.recruit(player, passenger))
            self.assertTrue(world.enter(passenger, crew))
            self.assertTrue(world.move_to(crew, 120, 100))
            world.save()
            world.step(90)
            expected = world.digest()
            self.assertGreater(world.position(crew)[0], start[0])
            world.restore()
            self.assertEqual(world.position(crew), start)
            self.assertEqual(world.container(passenger), crew)
            world.step(90)
            self.assertEqual(world.digest(), expected)
            with self.assertRaises(ValueError):
                world.step()

    def test_terrain_and_limits(self):
        with Simulation('Tests.ocf/PXSAndSmoke.ocs', build=BUILD) as world:
            self.assertEqual(world.size, (800, 400))
            self.assertEqual(world.material(280, 280), 'Tunnel')
            self.assertTrue(world.paint(10, 10, 'Earth'))
            self.assertTrue(world.paint(10, 10, ''))
            self.assertEqual(world.material(10, 10), '')
            with self.assertRaises(RuntimeError):
                Simulation('Tests.ocf/Minimal.ocs', build=BUILD)
            with self.assertRaises(ValueError):
                world.step(-1)
            world.step(3)
            self.assertGreater(world.particles, 0)
        with self.assertRaises(RuntimeError):
            world.step()

    def test_standard_resource(self):
        with tempfile.TemporaryDirectory(suffix='.ocs') as folder:
            Path(folder, 'Scenario.txt').write_text(
                '[Head]\nTitle=Resource test\n[Definitions]\n'
                'Definition1=Objects.ocd/Items.ocd/Resources.ocd/GoldBar.ocd\n',
                encoding='utf-8')
            with Simulation(folder, build=BUILD, seed=42) as world:
                bar = world.spawn('GoldBar', 100, 25)
                world.save()
                world.step(60)
                self.assertGreater(world.position(bar)[1], 25)
                result = world.digest()
                world.restore()
                world.step(60)
                self.assertEqual(world.digest(), result)

    def test_timeout_releases_worker(self):
        with self.assertRaisesRegex(TimeoutError, 'step'):
            with Simulation('Tests.ocf/PXSAndSmoke.ocs', build=BUILD) as world:
                world.timeout = 0.001
                world.step(300)
        with Simulation('Tests.ocf/Minimal.ocs', build=BUILD) as world:
            self.assertEqual(world.size, (800, 400))

    def test_cleanup_after_error(self):
        with self.assertRaisesRegex(RuntimeError, 'Cannot load'):
            Simulation('Tests.ocf/Random.ocs', build=BUILD)
        with Simulation('Tests.ocf/LocalDefsOnly.ocs', build=BUILD) as world:
            with self.assertRaisesRegex(RuntimeError, 'No checkpoint'):
                world.restore()
            self.assertEqual(world.objects, 0)


if __name__ == '__main__':
    if len(sys.argv) > 1:
        BUILD = Path(sys.argv.pop(1))
    unittest.main(failfast=True)
