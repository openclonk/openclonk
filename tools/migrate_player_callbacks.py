#!/usr/bin/env python3
"""One-time conversion of pre-proplist C4Script. Review the diff before committing."""
import argparse
from pathlib import Path
import re

# Keep integer consumers working at the boundary. The values now identify a
# participant for the whole round, so they need not be consecutive.
IDS = {name: name + "ID" for name in ("GetOwner", "GetController", "GetKiller", "GetTeam")}
IDS.update(GetPlayerByIndex="GetPlayerIDByIndex", GetTeamByIndex="GetTeamIDByIndex",
           GetPlayers="GetPlayerIDs")
TEAMS = {"InitializePlayer": (4,), "RemovePlayer": (1,), "InitializeScriptPlayer": (1,),
         "PreInitializePlayer": (), "InitializePlayerControl": (),
         "OnTeamSwitch": (1, 2), "RejectTeamSwitch": (1,)}
PLAYERS = {"PlayerControl": (0,), "Recruitment": (0,), "DeRecruitment": (0,),
           "MouseHover": (0,), "MouseDragDrop": (0,), "MouseSelection": (0,),
           "MouseSelectionAlt": (0,), "RelaunchPlayer": (0, 1), "OnOwnerChanged": (0, 1),
           "OnOwnerRemoved": (0,), "RejectHostilityChange": (0, 1),
           "OnHostilityChange": (0, 1), "OnWealthChanged": (0,),
           "Death": (0,), "Damage": (2,), "OnEnergyChange": (2,),
           "CalcValue": (1,), "CalcDefValue": (1,)}
MASK = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)
FUNC = re.compile(r'\b(?:func\s+(\w+)|(Damage)\s*=\s*func)\s*\(([^()]*)\)\s*\{')
IDENT = re.compile(r'\b(?:' + '|'.join(IDS) + r')\b(?=\s*\()')


def migrate(source):
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    changes = []
    for match in IDENT.finditer(code):
        name = match[0]
        prefix = code[:match.start()].rstrip()
        if prefix.endswith("func") or prefix.endswith("."):
            continue
        if name == "GetTeam" and not re.search(r"(?:GetPlayer\([^;{}]*\)|\b(?:\w*player|plr|victim))->$", prefix):
            continue
        changes.append((*match.span(), IDS[name]))
    for func in FUNC.finditer(code):
        name = func[1] or func[2]
        player_args = (4,) if re.fullmatch(r'Fx\w+Damage', name) else PLAYERS.get(name)
        if name not in TEAMS and player_args is None:
            continue
        args = func[3].split(',')
        if not args[0].strip():
            continue
        end = func.end()
        depth = 1
        while depth and end < len(code):
            depth += (code[end] == '{') - (code[end] == '}')
            end += 1
        if depth:
            raise ValueError(f"Unclosed {name}")
        body = code[func.end():end]
        aliases = {}
        params = {}
        offset = func.start(3)
        for i, arg in enumerate(args):
            param = re.fullmatch(r'\s*(?:int\s+)?(\w+)\s*', arg)
            if param and (i in (player_args or (0,)) or i in TEAMS.get(name, ())):
                old = param[1]
                new = old + '_ref'
                while re.search(r'\b' + new + r'\b', code[func.start():end]):
                    new += '_ref'
                params[old] = new
                changes.append((offset + len(arg) - len(arg.lstrip()), offset + param.end(1),
                                'proplist ' + new))
            offset += len(arg) + 1
        for old, new in params.items():
            if player_args or old == args[0].split()[-1]:
                for call in re.finditer(r'\bGetPlayer\(\s*' + old + r'\s*\)', body):
                    changes.append((func.end()+call.start(), func.end()+call.end(), new))
                aliases[old] = f'var {old} = ({new} && {new}.ID) ?? NO_OWNER;'
            else:
                aliases[old] = f'var {old} = ({new} && {new}.ID) ?? 0;'
        for call in re.finditer(r'\b_?inherited\(([^()]*)\)', body):
            for word in re.finditer(r'\b\w+\b', call[1]):
                if word[0] in params:
                    pos = func.end() + call.start(1) + word.start()
                    changes.append((pos, pos + len(word[0]), params[word[0]]))
        # Only introduce a numeric alias when the body still uses the old name.
        indent = re.match(r'[ \t]*', code[code.rfind('\n', 0, func.start())+1:])[0] + '\t'
        for old, alias in reversed(aliases.items()):
            for use in re.finditer(r'\b' + old + r'\b', body):
                pos = func.end() + use.start()
                if not any(start <= pos < stop for start, stop, _ in changes):
                    changes.append((func.end(), func.end(), '\n' + indent + alias))
                    break
    limit = len(source)
    for start, end, text in sorted(changes, reverse=True):
        if end > limit:
            raise ValueError("Overlapping edits require manual review")
        limit = start
        source = source[:start] + text + source[end:]
    return source


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path)
    parser.add_argument('--write', action='store_true', help='apply changes (default lists affected files)')
    args = parser.parse_args()
    for path in sorted(args.path.rglob('*.c')) if args.path.is_dir() else [args.path]:
        source = path.read_bytes().decode('utf-8', 'surrogateescape')
        result = migrate(source)
        if result != source:
            print(path)
            if args.write:
                path.write_bytes(result.encode('utf-8', 'surrogateescape'))


if __name__ == '__main__':
    main()
