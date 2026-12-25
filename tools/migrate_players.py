#!/usr/bin/env python3
"""Preview, check or apply a player API migration to unpacked scenario packs."""
import argparse
from pathlib import Path
import re
import sys

from check_legacy_calls import legacy_names, references
from migrate_player_callbacks import FUNC, IDENT, MASK, PLAYERS, TEAMS, finish, migrate
from migrate_scenario_starts import convert

SETTINGS = re.compile(r'(?m)^(?:\[(?:Player[1-4]|Animals|Environment)\]|(?:Vegetation|InEarth)(?:Level)?=)')
MODERN = re.compile(r'\b(?:GetPlayerByIndex|Get(?:Owner|Controller|Killer|Team))\s*\([^()]*\)\s*(?:->|\.)')


def script_changes(source, names, legacy_accessors):
    """Classify callback parameters before rewriting overloaded getter names."""
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    old, new = [], []
    for func in FUNC.finditer(code):
        name = func[1] or func[2]
        args = func[3].split(',')
        positions = (4,) if re.fullmatch(r'Fx\w+Damage', name) else PLAYERS.get(name, (0,) if name in TEAMS else ())
        for i in positions:
            if i < len(args) and args[i].strip() not in ('', '...'):
                (new if args[i].strip().startswith('proplist ') else old).append(func.start())
    modern = MODERN.search(code)
    if modern:
        new.append(modern.start())
    calls = list(references(source, names))
    if new and (old or calls):
        return source, ([(pos, 'mixed API versions, review callback') for pos in old]
                        + [(pos, 'mixed API versions, review ' + name) for pos, name in calls])
    if new:
        return source, []
    getter = IDENT.search(code)
    if not (old or calls or legacy_accessors):
        if getter and migrate(source) != source:
            return source, [(getter.start(), 'ambiguous getter, review or use --legacy-accessors on old sources')]
        return source, []
    try:
        result = finish(migrate(source))
    except ValueError as exc:
        return source, [(old[0] if old else calls[0][0] if calls else 0, str(exc))]
    # Locate unresolved names in the original input, before inserting aliases.
    remaining = {name for _, name in references(result, names)}
    return result, [(pos, 'review ' + name) for pos, name in calls if name in remaining]


def main(argv=None, *, scripts_only=False):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--dry-run', action='store_true', help='preview changes (default)')
    mode.add_argument('--write', action='store_true', help='write after checking the entire input')
    mode.add_argument('--check', action='store_true', help='exit nonzero if migration is needed')
    parser.add_argument('--legacy-accessors', action='store_true', help='treat ambiguous getters as old integer getters')
    args = parser.parse_args(argv)
    root = args.root
    if not root.is_dir() and not (root.is_file() and root.suffix.lower() == '.c'):
        parser.error('expected an unpacked directory or a C4Script file')
    files = sorted(root.rglob('*')) if root.is_dir() else [root]
    names = legacy_names()
    edits = {}
    issues = []

    def report(path, source, offset, message):
        line = source.count('\n', 0, offset) + 1
        issues.append(f'{path}:{line}: {message}')

    def read(path):
        return path.read_bytes().decode('utf-8', 'surrogateescape')

    for path in files:
        if path.suffix.lower() != '.c' or not path.is_file():
            continue
        source = read(path)
        result, warnings = script_changes(source, names, args.legacy_accessors)
        for pos, message in warnings:
            report(path, source, pos, message)
        if result != source:
            edits[path] = result

    for path in files:
        if scripts_only or path.name.lower() != 'scenario.txt' or not path.is_file():
            continue
        source = read(path)
        match = SETTINGS.search(source)
        if not match:
            continue
        script = next((p for p in path.parent.iterdir() if p.name.lower() == 'script.c'), path.with_name('Script.c'))
        old = edits.get(script)
        if old is None:
            old = read(script) if script.exists() else ''
        try:
            updated, extra = convert(source.replace('\r\n', '\n'))
        except ValueError as exc:
            report(path, source, match.start(), str(exc))
            continue
        conflict = re.search(r'\b(?:PlayerStarts|PlayerStart\d+|InitializeScenarioEnvironment)\b', old)
        if extra and conflict:
            report(script, old, conflict.start(), 'review existing scenario initialization')
            continue
        edits[path] = updated.replace('\n', '\r\n') if '\r\n' in source else updated
        if extra:
            newline = '\r\n' if '\r\n' in (old or source) else '\n'
            edits[script] = old + (newline * 2 if old else '') + extra.replace('\n', newline)

    for path in sorted(edits):
        if path.is_symlink():
            report(path, '', 0, 'review symbolic link before writing')
        print(path)
    for issue in issues:
        print(issue, file=sys.stderr)
    if issues:
        return 2
    if args.write:
        for path, result in edits.items():
            path.write_bytes(result.encode('utf-8', 'surrogateescape'))
    return int(args.check and bool(edits))


if __name__ == '__main__':
    raise SystemExit(main())
