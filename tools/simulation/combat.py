# Distributed under the ISC license. See COPYING.
"""Measure a standard Sword swing after walking to a chosen distance."""
import argparse
import json
from pathlib import Path

from gameplay import gameplay
from openclonk import ROOT

SWING_FRAMES = 104
SCENARIO = 'Tests.ocf/Minimal.ocs'


def prepare_floor(world):
    world.script('ClearFreeRect(50, 10, 300, 150)')
    if not world.script('DrawMaterialQuad("Earth", 50,120, 350,120, 350,150, 50,150)'):
        raise RuntimeError('Could not draw the arena floor')


def swing(distance=12, seed=42, build=ROOT / 'build'):
    if type(distance) is not int or not 8 <= distance <= 60:
        raise ValueError('Choose a distance from 8 to 60 pixels')
    with gameplay(SCENARIO, seed, build=build, frames=SWING_FRAMES) as world:
        return run_swing(world, distance)


def run_swing(world, distance):
    """Run on a freshly loaded, paused Minimal.ocs session."""
    world.step()  # Let the server's Tester join.
    player = world.user()
    enemy = world.join('Enemy', 0xff0000)
    attacker, target = world.crew(player), world.crew(enemy)
    if not world.script(f'SetHostility({player}, {enemy}, true, true)'):
        raise RuntimeError('Could not establish hostility')
    prepare_floor(world)
    for obj, x in [(attacker, 100), (target, 180)]:
        world.script(f'Object({obj})->SetPosition({x}, 105)')
    sword = world.give(attacker, 'Sword')
    world.step(20)
    start = world.position(attacker)
    if not world.move_to(attacker, 180 - distance, 110):
        raise RuntimeError('Movement rejected')
    world.step(60)
    x, y = world.position(attacker)
    tx, ty = world.position(target)
    before = world.energy(target)
    if not world.use(attacker, sword, tx - x, ty - y):
        raise RuntimeError('Sword use rejected')
    world.step(20)
    after = world.energy(target)
    if 'ERROR:' in world.log:
        raise RuntimeError(world.log[-2000:])
    return dict(seed=world.seed, frame=world.frame, start=start, attack=(x, y),
                target=(tx, ty), distance=tx - x, before=before, after=after,
                damage=before - after, alive=world.is_alive(target))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--seed', type=int, default=42)
    parser.add_argument('--distance', type=int, default=12)
    args = parser.parse_args()
    print(json.dumps(swing(args.distance, args.seed, args.build)))
