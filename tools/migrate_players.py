#!/usr/bin/env python3
"""Preview, check or apply a player API migration to unpacked scenario packs."""
import argparse
from pathlib import Path
import re
import sys

from check_legacy_calls import legacy_names, references
from migrate_player_callbacks import (FUNC, IDENT, MASK, PLAYER_HELPER, SCRIPT_PLAYERS, TEAMS,
                                      finish, migrate, migrate_helpers, player_positions)
from migrate_scenario_starts import SECTION_ISSUE, convert, is_section

SETTINGS = re.compile(r'(?m)^(?:\[(?:Player[1-4]|Animals|Environment)\]|(?:Vegetation|InEarth)(?:Level)?=)')
GETTER = r'\b(?:GetPlayers|GetPlayerByIndex|GetTeamByIndex|Get(?:Owner|Controller|Killer|Team))\s*\([^()]*\)'
MODERN = re.compile(GETTER + r'\s*(?:->|\.)')
STORED = re.compile(r'\b(\w+)\s*(?:=\s*(?:\w+\s*->\s*)?|\s+in\s+)' + GETTER)
LITERAL = re.compile(
    r'\b(?:SetOwner|SetController|SetKiller)\s*\(\s*(\d+)\s*\)'
    r'|\bCreateObject(?:Above)?\s*\((?:[^,();]*,){3}\s*(\d+)\s*[,)]'
    r'|\bGet(?:Owner|Controller|Killer)(?:ID)?\s*\(\s*\)\s*[!=]=\s*(\d+)\b'
    r'|\b(\d+)\s*[!=]=\s*(?:\w+->)?Get(?:Owner|Controller|Killer)(?:ID)?\s*\(')
DIRECT = re.compile(r'\b(' + '|'.join((*SCRIPT_PLAYERS, 'InitializePlayer', 'InitializeScriptPlayer',
                                      'RemovePlayer', 'RelaunchPlayer', 'RelaunchPosition')) + r')\s*\(')


def dereferenced(name, code):
    return re.search(r'\b' + re.escape(name) + r'\s*(?:->|\.)', code)


def script_changes(source, names, legacy_accessors, keep_accessors=False):
    """Classify callback parameters before rewriting overloaded getter names."""
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    old, new, issues = [], [], []
    funcs = list(FUNC.finditer(code))
    for n, func in enumerate(funcs):
        name = func[1] or func[2]
        args = func[3].split(',')
        positions = player_positions(name, args) or ((0,) if name in TEAMS else ())
        body = code[func.end():funcs[n + 1].start() if n + 1 < len(funcs) else len(code)]
        for i in positions:
            if i >= len(args) or args[i].strip() in ('', '...'):
                continue
            arg = args[i].split()
            if arg[0] == 'proplist' or dereferenced(arg[-1], body):
                new.append(func.start())
            elif arg[0] == 'int':
                old.append(func.start())
            else:
                issues.append((func.start(), 'ambiguous callback parameter, specify int or proplist'))
    new.extend(m.start() for m in MODERN.finditer(code))
    for match in STORED.finditer(code):
        if dereferenced(match[1], code[match.end():]):
            new.append(match.start())
    calls = list(references(source, names))
    if new and (old or calls):
        issues.extend((pos, 'mixed API versions, review callback') for pos in old)
        issues.extend((pos, 'mixed API versions, review ' + name) for pos, name in calls)
    if new:
        # IDs start at one, so zero is an old position even in modern code.
        issues.extend((m.start(), 'review literal player position, use an explicit player or ID')
                      for m in LITERAL.finditer(code) if int(m[m.lastindex]) == 0)
    if new or issues:
        return source, issues

    helper_calls = list(PLAYER_HELPER.finditer(code))
    helpers = {m.start(1) for m in helper_calls}
    ambiguous = [m.start(1) for m in helper_calls if not re.match(
        r'(?:GetPlayer(?:ByIndex)?|(?:\w+->)?GetOwner)\s*\(', code[m.end():])]
    for dispatch in re.finditer(r'\bGameCall(?:Ex)?\s*\(', code):
        literal = re.match(r'\s*"~?(\w+)"', source[dispatch.end():])
        if literal and (literal[1] in SCRIPT_PLAYERS or literal[1] in TEAMS):
            issues.append((dispatch.start(), 'review arguments passed to ' + literal[1]))
    for match in DIRECT.finditer(code):
        if match.start() in helpers:
            continue
        if not re.search(r'\bfunc\s*$', code[:match.start()]):
            issues.append((match.start(), 'review direct call to ' + match[1]))
    issues.extend((m.start(), 'review literal player position, use an explicit player or ID')
                  for m in LITERAL.finditer(code))
    for match in re.finditer(r'\bGetPlayer\s*\(\s*(\d+)\s*\)', code):
        if match[1] == '0' or old or calls or legacy_accessors:
            issues.append((match.start(), 'review GetPlayer literal, use GetPlayerByIndex for positions'))
    for loop in re.finditer(r'\bfor\s*\(\s*(?:var\s+)?(\w+)\s*=[^;]*;[^;]*\bGetPlayerCount\s*\(', code):
        for pos, name in calls:
            if pos > loop.start() and re.match(r'\w+\s*\(\s*' + loop[1] + r'\s*[,)]', code[pos:]):
                issues.append((pos, 'loop index passed to ' + name + ', use GetPlayerByIndex'))
    if issues:
        return source, issues
    getter = IDENT.search(code)
    if not (old or calls or legacy_accessors):
        if ambiguous and not keep_accessors:
            return source, [(pos, 'ambiguous player helper, review or use --legacy-accessors') for pos in ambiguous]
        if getter and not keep_accessors and migrate(source) != source:
            return source, [(getter.start(), 'ambiguous getter, review or use --legacy-accessors on old sources')]
        return source, []
    try:
        result = finish(migrate_helpers(migrate(source)))
    except ValueError as exc:
        return source, [(old[0] if old else calls[0][0] if calls else min(helpers, default=0), str(exc))]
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
    getters = parser.add_mutually_exclusive_group()
    getters.add_argument('--keep-accessors', action='store_true', help='keep ambiguous getter-only files unchanged')
    getters.add_argument('--legacy-accessors', action='store_true', help='treat ambiguous getters as old integer getters')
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
        result, warnings = script_changes(source, names, args.legacy_accessors, args.keep_accessors)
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
        if is_section(path):
            report(path, source, match.start(), SECTION_ISSUE)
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
        updated = updated.replace('\n', '\r\n') if '\r\n' in source else updated
        if updated != source:
            edits[path] = updated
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
