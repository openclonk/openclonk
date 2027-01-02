#!/usr/bin/env python3
"""Move legacy Scenario.txt starting equipment and placement into C4Script."""
import argparse
from pathlib import Path
import re
import sys

# A third-party pack may implement a name absent from the bundled definitions.
# Never drop one unless the caller explicitly identifies it as obsolete.
OBSOLETE = set()
PLACEMENT = {"Vegetation", "VegetationLevel", "InEarth", "InEarthLevel"}


def entries(value):
    for item in value.strip('; ').split(';'):
        if not item:
            continue
        name, _, count = item.partition('=')
        if not re.fullmatch(r'\w+', name):
            raise ValueError(f"Invalid definition {name}")
        if name in OBSOLETE:
            print(f"Skipping explicitly excluded definition {name}", file=sys.stderr)
            continue
        yield name, int(count or '1')


def start_value(key, value):
    if key == 'Position':
        return '[' + ', '.join(str(int(n)) for n in value.split(',')) + ']'
    if key == 'EnforcePosition':
        return 'true' if int(value) else 'false'
    if key == 'Knowledge':
        values = list(dict.fromkeys(name for name, _ in entries(value)))
    elif key in ('Crew', 'Buildings', 'Material', 'Vehicles', 'BaseMaterial', 'BaseProduction'):
        # The old engine placed at least one crew member per entry.
        least = 1 if key == 'Crew' else 0
        values = [f'[{name}, {max(count, least)}]' for name, count in entries(value)]
    else:
        raise ValueError(f"Unknown player setting {key}")
    return '[' + ', '.join(values) + ']'


def environment(settings):
    lines = []
    for key, divisor in [('Vegetation', '50'), ('InEarth', '5000')]:
        if key not in settings:
            continue
        choices = [name for name, n in entries(settings[key]) for _ in range(n)][:100]
        if not choices:
            continue
        level = settings.get(key+'Level', '50,30' if key == 'Vegetation' else '50')
        values = list(map(int, level.split(',')))
        std, rnd, low, high = values + [50, 0, 0, 100][len(values):]
        if rnd:
            scale = f'BoundBy({std} + Random({2*rnd+1}) - {rnd}, {low}, {high})'
        else:
            scale = str(max(low, min(std, high)))
        name = key.lower()
        lines.append(f'var {name} = [{", ".join(choices)}];')
        size = 'LandscapeWidth()' if key == 'Vegetation' else 'LandscapeWidth() * LandscapeHeight()'
        lines.append(f'for (var i = {size} / {divisor} * {scale} / 100; i > 0; --i)')
        pick = f'{name}[Random(GetLength({name}))]'
        if key == 'Vegetation':
            lines.append(f'\tPlaceVegetation({pick}, 0, 0, LandscapeWidth(), LandscapeHeight(), -1);')
        else:
            lines.append(f'\tPlaceInEarth({pick});')
    for key, action in [('Animal', 'PlaceAnimal'), ('Nest', 'PlaceInEarth'), ('Objects', 'CreateObject')]:
        for name, count in entries(settings.get(key, '')):
            lines.append(f'for (var i = 0; i < {count}; ++i) {action}({name});')
    if lines:
        return 'protected func InitializeScenarioEnvironment()\n{\n\t' + '\n\t'.join(lines) + '\n}\n'
    return ''


def is_section(path):
    """The engine loads no Script.c from scenario sections."""
    return re.fullmatch(r'Sect.*\.ocg', path.parent.name, re.I) is not None


SECTION_ISSUE = ('scenario sections cannot run start or placement scripts, '
                 'move these settings to the main scenario by hand')


def convert(source):
    starts = [{} for _ in range(4)]
    placement = {}
    kept = []
    for block in re.split(r'(?m)(?=^\[)', source):
        header, _, body = block.partition('\n')
        player = re.fullmatch(r'\[Player([1-4])\]', header.strip())
        if not player and header.strip() not in ('[Landscape]', '[Animals]', '[Environment]'):
            kept.append(block)
            continue
        rest = [header]
        for line in body.splitlines():
            key, sep, value = line.strip().partition('=')
            if line.lstrip().startswith((';', '#', '//')):
                rest.append(line)
            elif not sep:
                if line.strip() or header.strip() == '[Landscape]':
                    rest.append(line)
            elif player:
                if key == 'Wealth':  # Already ignored by the player proplist engine.
                    continue
                item = start_value(key, value)
                if (key, item) != ('Crew', '[[Clonk, 1]]'):
                    starts[int(player[1])-1][key] = item
            elif key in PLACEMENT or key in ('Animal', 'Nest', 'Objects'):
                placement[key] = value
            elif header.strip() == '[Landscape]':
                rest.append(line)
            else:
                raise ValueError(f'Unknown {header.strip()} setting {key}')
        if len(rest) > 1:
            if header.strip() != '[Landscape]' and all(
                    line.lstrip().startswith((';', '#', '//')) for line in rest[1:]):
                rest.pop(0)  # Preserve comments without leaving an obsolete section.
            kept.append('\n'.join(rest) + '\n')
    extra = ''
    if any(starts):
        names = {}
        slots = []
        for start in starts:
            if not start:
                slots.append('nil')
                continue
            data = ',\n\t'.join(f'{k} = {v}' for k, v in start.items())
            if data not in names:
                name = 'PlayerStarts' if starts.count(start) == 4 else f'PlayerStart{len(names)+1}'
                names[data] = name
                extra += f'static const {name} = {{\n\t{data}\n}};\n'
            slots.append(names[data])
        if len(set(slots)) > 1:
            extra += f'static const PlayerStarts = [{", ".join(slots)}];\n'
    extra += environment(placement)
    return ''.join(kept).rstrip()+'\n', extra


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--exclude', action='append', default=[], metavar='ID',
                        help='omit an unresolved definition (repeatable)')
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    OBSOLETE.update(args.exclude)
    for path in sorted(args.root.rglob('Scenario.txt')):
        source = path.read_text(encoding='utf-8')
        if not re.search(r'(?m)^(?:\[(?:Player[1-4]|Animals|Environment)\]|(?:Vegetation|InEarth)(?:Level)?=)', source):
            continue
        if is_section(path):
            raise ValueError(f'{path}: {SECTION_ISSUE}')
        updated, extra = convert(source)
        script = next((p for p in path.parent.iterdir() if p.name.lower() == 'script.c'), path.with_name('Script.c'))
        old = script.read_text(encoding='utf-8') if script.exists() else ''
        if extra and ('static const PlayerStarts' in old or 'func InitializeScenarioEnvironment(' in old):
            raise ValueError(f'Review existing initialization in {script}')
        print(path)
        if args.write:
            if extra:
                script.write_text((old.rstrip()+'\n\n'+extra).lstrip('\n'), encoding='utf-8')
            path.write_text(updated, encoding='utf-8')


if __name__ == '__main__':
    main()
