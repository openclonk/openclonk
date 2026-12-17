# Distributed under the ISC license. See COPYING.
"""Measure a standard Sword swing after walking to a chosen distance."""
import argparse
import json
from pathlib import Path

from gameplay import gameplay
from openclonk import ROOT

SWING_FRAMES = 104
SCENARIO = 'Tests.ocf/Minimal.ocs'
FLOOR = ('ClearFreeRect(50, 10, 300, 150)',
         'DrawMaterialQuad("Earth", 50,120, 350,120, 350,150, 50,150)')


def prepare_floor(world):
    _, drawn = world.scripts(*FLOOR)
    if not drawn:
        raise RuntimeError('Could not draw the arena floor')


def _validate_distance(distance):
    if type(distance) is not int or not 8 <= distance <= 60:
        raise ValueError('Choose a distance from 8 to 60 pixels')


def swing(distance=12, seed=42, build=ROOT / 'build'):
    _validate_distance(distance)
    with gameplay(SCENARIO, seed, build=build, frames=SWING_FRAMES) as world:
        return run_swing(world, distance)


def run_swing(world, distance):
    """Run on a freshly loaded, paused Minimal.ocs session."""
    _, crew = _join(world)
    return _fight(world, *crew, distance)


def _join(world):
    world.step()  # Let the server's Tester join.
    player = world.user()
    enemy = world.join('Enemy', 0xff0000)
    attacker, target, hostile = world.scripts(
        f'GetCrew({player}, 0)->ObjectNumber()', f'GetCrew({enemy}, 0)->ObjectNumber()',
        f'SetHostility({player}, {enemy}, true, true)')
    if not hostile:
        raise RuntimeError('Could not establish hostility')
    return (player, enemy), (attacker, target)


def _replace_crew(world, players):
    # Recruit before removing the old crew to avoid elimination. Removing a
    # Clonk drops its inventory, so explicitly remove the previous Sword.
    crew = world.scripts(*(
        f'var old = GetCrew({player}), fresh = CreateObject(Clonk, {x}, 105, {player}); '
        f'fresh->MakeCrewMember({player}); SetCursor({player}, fresh); '
        'var item = old->FindContents(Sword); if (item) item->RemoveObject(); '
        'old->RemoveObject(); return fresh->ObjectNumber();'
        for player, x in zip(players, (100, 180))))
    world.step(4)  # Match the four join frames of the first round.
    return crew


def _validate_series(distances):
    if not 1 <= len(distances) <= 100000 // SWING_FRAMES:
        raise ValueError('Series must fit in the 100000-frame session budget')
    for distance in distances:
        _validate_distance(distance)


def engine_series(distances, seed=42, build=ROOT / 'build'):
    """Submit one schedule and collect all observations after the final frame."""
    _validate_series(distances)
    frames = len(distances) * SWING_FRAMES
    scenario = Path(__file__).resolve().with_name('SwordBatch.ocs')
    with gameplay(scenario, seed, build=build, frames=frames) as world:
        if not world.script(f'GameCall("BeginSeries", {json.dumps(list(distances))})'):
            raise RuntimeError('Could not start Sword series')
        world.step(frames)
        queries = [f'GameCall("SeriesResult", {i})' for i in range(len(distances))]
        *rows, probe = world.scripts(*queries, 'Random(1000000)')
        if 'ERROR:' in world.log:
            raise RuntimeError(world.log[-2000:])
        rounds = []
        for index, (distance, row) in enumerate(zip(distances, rows), 1):
            if row is None:
                raise RuntimeError(f'Sword series stopped in round {index}')
            frame, sx, sy, x, y, tx, ty, before, after, alive = json.loads(row)
            if frame != index * SWING_FRAMES:
                raise RuntimeError(f'Unexpected frame {frame} for round {index}')
            rounds.append(dict(requested_distance=distance, seed=seed, frame=frame,
                               start=(sx, sy), attack=(x, y), target=(tx, ty),
                               distance=tx - x, before=before, after=after,
                               damage=before - after, alive=alive))
        return dict(rounds=rounds, rng_probe=probe)


def swing_series(distances, seed=42, build=ROOT / 'build'):
    """One continuous random stream. Reproduce by replaying the entire sequence."""
    _validate_series(distances)
    rounds = []
    with gameplay(SCENARIO, seed, build=build, frames=len(distances) * SWING_FRAMES) as world:
        players, crew = _join(world)
        for index, distance in enumerate(distances):
            if index:
                crew = _replace_crew(world, players)
            result = _fight(world, *crew, distance, check_arena=True)
            rounds.append(dict(requested_distance=distance, **result))
        # Sample only after the final swing so observation cannot affect later rounds.
        return dict(rounds=rounds, rng_probe=world.script('Random(1000000)'))


def _fight(world, attacker, target, distance, *, check_arena=False):
    prepare_floor(world)
    _, _, sword = world.scripts(
        f'Object({attacker})->SetPosition(100, 105)',
        f'Object({target})->SetPosition(180, 105)',
        f'Object({attacker})->CreateContents(Sword)->ObjectNumber()')
    world.step(20)
    start = world.position(attacker)
    if not world.move_to(attacker, 180 - distance, 110):
        raise RuntimeError('Movement rejected')
    world.step(60)
    x, y, tx, ty, before = world.scripts(
        f'Object({attacker})->GetX()', f'Object({attacker})->GetY()',
        f'Object({target})->GetX()', f'Object({target})->GetY()',
        f'Object({target})->GetEnergy()')
    if not world.use(attacker, sword, tx - x, ty - y):
        raise RuntimeError('Sword use rejected')
    world.step(20)
    checks = ('ObjectCount(Find_ID(Clonk))', 'ObjectCount(Find_ID(Sword))') if check_arena else ()
    after, alive, *counts = world.scripts(
        f'Object({target})->GetEnergy()', f'Object({target}) && Object({target})->GetAlive()', *checks)
    if check_arena and (counts != [2, 1] or before != 50):
        raise RuntimeError(f'Unexpected arena state: Clonk/Sword counts {counts}, energy {before}')
    if 'ERROR:' in world.log:
        raise RuntimeError(world.log[-2000:])
    return dict(seed=world.seed, frame=world.frame, start=start, attack=(x, y),
                target=(tx, ty), distance=tx - x, before=before, after=after,
                damage=before - after, alive=alive)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build')
    parser.add_argument('--seed', type=int, default=42)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--distance', type=int, default=12)
    mode.add_argument('--series', type=int, nargs='+', metavar='DISTANCE')
    mode.add_argument('--batch', type=int, nargs='+', metavar='DISTANCE')
    args = parser.parse_args()
    if args.batch:
        print(json.dumps(engine_series(args.batch, args.seed, args.build)))
    elif args.series:
        print(json.dumps(swing_series(args.series, args.seed, args.build)))
    else:
        print(json.dumps(swing(args.distance, args.seed, args.build)))
