# Distributed under the ISC license. See COPYING.
import sys
import unittest
from pathlib import Path

from gameplay import gameplay
from openclonk import ROOT, Simulation

BUILD = ROOT / 'build'


class GameplayTest(unittest.TestCase):
    def test_reload(self):
        with gameplay('Tests.ocf/Minimal.ocs', build=BUILD, frames=2) as world:
            world.step()
            world.give(world.crew(world.user()), 'GoldBar')
            world.reload()
            self.assertEqual(world.frame, 0)
            self.assertEqual(world.remaining, 1)
            world.step()
            self.assertFalse(world.has_item(world.crew(world.user()), 'GoldBar'))
            with self.assertRaises(ValueError):
                world.step()

    def test_grouped_scripts(self):
        with gameplay('Tests.ocf/Minimal.ocs', build=BUILD, frames=1) as world:
            self.assertEqual(world.scripts('1', 'true', 'nil', '"hello"'), (1, True, None, 'hello'))
            self.assertEqual(world.frame, 0)
            with self.assertRaises(ValueError):
                world.scripts('1', '')
            with self.assertRaisesRegex(RuntimeError, 'Script 2'):
                world.scripts('1', 'MissingScriptProbe()', '3')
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
            world.script('ClearFreeRect(50, 10, 100, 150)')
            self.assertTrue(world.script('DrawMaterialQuad("Earth", 50,120, 150,120, 150,150, 50,150)'))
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
