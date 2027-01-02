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
TEAMS = {"RelaunchPosition": (1,), "InitializePlayer": (4,), "RemovePlayer": (1,), "InitializeScriptPlayer": (1,),
         "PreInitializePlayer": (), "InitializePlayerControl": (),
         "OnTeamSwitch": (1, 2), "RejectTeamSwitch": (1,)}
HELPER_NAMES = (
    "DoRelaunch", "SetPlayerRelaunchCount", "GetPlayerRelaunchCount", "DoPlayerRelaunchCount",
    "DoPlayerStart", "DeactivatePlayerControls", "ReactivatePlayerControls", "FindRelaunchPos",
    "GetPlayerClearedCheckpoints",
)
SCRIPT_PLAYERS = {
    "OnPlayerRelaunch": (0,), "OnPlayerRelaunchCountChanged": (0,),
    "OnPlayerActivatedRestart": (0,), "OnClonkEnteredRelaunch": (1,),
    "OnClonkLeftRelaunch": (1,), "OnClonkDeath": (1,), "OnRocketDeath": (1,),
    "OnClonkRecruitment": (1,), "OnClonkDeRecruitment": (1,),
    "OnCrewRecruitment": (1,), "OnCrewDeRecruitment": (1,), "OnCrewDeath": (1,),
    "GetAdditionalPlayerRelaunchString": (1, 2), "DeathEffects": (0,),
    "OnGuideMessageRemoved": (0,), "OnGuideMessageShown": (0,),
    "OnIntroSequenceFinished": (0,), "OnGoalCompleted": (0,),
    "GivePlrBonus": (0,), "OnPlayerRespawn": (0,), "OnCountdownFinished": (0,),
    **dict.fromkeys(HELPER_NAMES, (0,)),
}
# Unlike global functions these helpers keep their receiver and method name.
PLAYER_HELPER = re.compile(r'->~?(' + '|'.join(HELPER_NAMES) + r')\s*\(\s*')
PLAYERS = {**SCRIPT_PLAYERS, "PlayerControl": (0,), "Recruitment": (0,), "DeRecruitment": (0,),
           "MouseHover": (0,), "MouseDragDrop": (0,), "MouseSelection": (0,),
           "MouseSelectionAlt": (0,), "RelaunchPlayer": (0, 1), "OnOwnerChanged": (0, 1),
           "OnOwnerRemoved": (0,), "RejectHostilityChange": (0, 1),
           "OnHostilityChange": (0, 1), "OnWealthChanged": (0,),
           "Death": (0,), "Damage": (2,), "OnEnergyChange": (2,),
           "CalcValue": (1,), "CalcDefValue": (1,),
           "IsFulfilled": (0,), "InputCallback": (1,), "InflameLandscape": (2,)}
MASK = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)
FUNC = re.compile(r'\b(?:func\s+(\w+)|(Damage)\s*=\s*func)\s*\(([^()]*)\)\s*\{')
IDENT = re.compile(r'\b(?:' + '|'.join(IDS) + r')\b(?=\s*\()')


def player_positions(name, args):
    if re.fullmatch(r'Fx\w+Damage', name):
        return (4,)
    if re.fullmatch(r'\w+_(JoinPlayer|RemovePlayer)', name):
        # Sequence methods receive the player. Scenario fallbacks also receive the sequence.
        return (1,) if len(args) > 1 and args[1].strip() != '...' else (0,)
    if name == 'OnPlayerRespawn' and args[0].strip().startswith('object '):
        return (1,)  # Parkour checkpoint method, as opposed to the scenario callback.
    if name == 'Activate':
        # Goals and rules receive one player. Custom methods may use the name differently.
        return (0,) if re.fullmatch(r'\s*(?:(?:int|proplist)\s+\w+|(?:by_?)?(?:plr|player))\s*', ','.join(args)) else None
    return PLAYERS.get(name)


def migrate_helpers(source):
    """Rewrite the first argument only when converting a known legacy file."""
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    changes = []
    for call in PLAYER_HELPER.finditer(code):
        arg = re.match(r'(?:\w+(?:\.\w+)*|(?:\w+->)?GetOwnerID\(\)|GetPlayerIDByIndex\(\w+\))(?=\s*[,)])',
                       code[call.end():])
        if not arg or arg[0] in ('nil', 'NO_OWNER'):
            raise ValueError('Review the player argument to ' + call[0].strip())
        changes.append((call.end(), call.end() + arg.end(), player_expression(arg[0])))
    for start, end, replacement in reversed(changes):
        source = source[:start] + replacement + source[end:]
    return source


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
        args = func[3].split(',')
        player_args = player_positions(name, args)
        if name not in TEAMS and player_args is None:
            continue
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
        # Old InitializePlayer had a base between y and team. Remove matching
        # forwarding arguments, but never guess how to replace a used base.
        if name == 'InitializePlayer' and len(args) >= 4:
            base = re.fullmatch(r'\s*(?:object\s+)?(\w+)\s*', args[3])
            if (not re.match(r'\s*(?:proplist\b|\.\.\.)', args[3])
                    and not (base and ('object' in args[3] or base[1].lower() in ('base', 'pbase')))):
                raise ValueError("Ambiguous fourth InitializePlayer argument. Identify the old base explicitly.")
            if base and ('object' in args[3] or base[1].lower() in ('base', 'pbase')):
                start = func.start(3) + len(','.join(args[:3]))
                changes.append((start, start + len(args[3]) + 1, ''))
                for call in re.finditer(r'\b_?inherited\((?:[^,()]*,){2}[^,()]*(,\s*' + base[1] + r'\s*)(?=[,)])', body):
                    changes.append((func.end()+call.start(1), func.end()+call.end(1), ''))
                for use in re.finditer(r'\b' + base[1] + r'\b', body):
                    if not any(a <= func.end()+use.start() < b for a, b, _ in changes):
                        raise ValueError("InitializePlayer uses the removed base argument. Select the building explicitly.")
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


def player_expression(expr, indices=True):
    if indices and expr.isdecimal():
        return f'GetPlayerByIndex({expr})'
    if expr.startswith('GetPlayerIDByIndex('):
        return expr.replace('GetPlayerIDByIndex(', 'GetPlayerByIndex(', 1)
    if re.fullmatch(r'(?:\w+->)?Get(?:Owner|Controller|Killer)ID\(\)', expr):
        return expr[:-4] + '()'
    return 'GetPlayer(' + expr + ')'


# Shared with the legacy-call checker so retired names remain detectable.
METHODS = {
    'GetCrew': 'GetCrew', 'GetCrewCount': 'GetCrewCount', 'GetCursor': 'GetCursor',
    'GetHiRank': 'GetHiRank', 'GetPlayerColor': 'GetColor', 'GetPlayerName': 'GetName',
    'GetPlayerTeam': 'GetTeamID', 'GetPlayerControlAssignment': 'GetControlAssignment',
    'GetPlayerControlEnabled': 'GetControlEnabled', 'GetPlayerControlState': 'GetControlState',
    'GetPlrExtraData': 'GetExtraData', 'GetPlrView': 'GetViewTarget',
    'GetPlrViewMode': 'GetViewMode', 'GetViewCursor': 'GetViewCursor',
    'SetViewCursor': 'SetViewCursor', 'ResetCursorView': 'ResetCursorView',
    'SetCursor': 'SetCursor', 'SetPlrExtraData': 'SetExtraData', 'SetPlrView': 'SetViewTarget',
    'SetPlayerControlEnabled': 'SetControlEnabled', 'SetPlayerTeam': 'SetTeam',
    'SetPlayerViewLock': 'SetViewLocked', 'EliminatePlayer': 'Eliminate',
    'SurrenderPlayer': 'Surrender', 'GetWealth': 'GetWealth', 'GetTaggedPlayerName': 'GetTaggedName',
    'DoWealth': 'DoWealth', 'SetWealth': 'SetWealth',
}
METHODS.update({op + noun: op + noun for op in ('Get', 'Set', 'Do')
                for noun in ('BaseMaterial', 'BaseProduction')})
PROPERTIES = {'GetPlayerType': 'Type', 'GetPlrClonkSkin': 'CrewSkin',
              'GetPlayerScore': 'Score', 'GetScriptPlayerExtraID': 'ExtraID'}
SPECIAL = {'SetPlrKnowledge', 'GetPlrKnowledge', 'GetPlayerID', 'GetPlayerByID', 'GetPlayerScoreGain', 'GetPlayerZoomLimits',
           'DoPlayerScore', 'SetFoW', 'GetTeamColor', 'GetTeamName'}


def simplify_aliases(source):
    """Reuse callback references, dropping numeric aliases that become unused."""
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    changes = []
    for func in FUNC.finditer(code):
        if func[1] not in TEAMS and player_positions(func[1] or func[2], func[3].split(',')) is None:
            continue
        end, depth = func.end(), 1
        while depth and end < len(code):
            depth += (code[end] == '{') - (code[end] == '}')
            end += 1
        body = code[func.end():end]
        for alias in re.finditer(r'\bvar (\w+) = (?:(\w+)\.ID|\((\w+) && \3\.ID\) \?\? NO_OWNER);', body):
            old, plain, optional = alias.groups()
            ref = plain or optional
            if not re.search(r'\bproplist\s+' + ref + r'\b', func[3]):
                continue
            tail = body[alias.end():]
            if re.search(r'\b(?:' + old + '|' + ref + r')\s*(?:=(?!=)|\+\+|--|[-+*/]=)', tail):
                continue
            uses = list(re.finditer(r'\bGetPlayer\(' + old + r'\)', tail))
            start = func.end() + alias.end()
            for use in uses:
                changes.append((start + use.start(), start + use.end(), ref))
            if len(uses) == len(re.findall(r'\b' + old + r'\b', tail)):
                pos = func.end() + alias.start()
                line = source.rfind('\n', 0, pos)
                if line >= 0 and not source[line:pos].strip():
                    pos = line
                changes.append((pos, start, ''))
    for start, stop, replacement in sorted(changes, reverse=True):
        source = source[:start] + replacement + source[stop:]
    return source


def scoreboard_targets(code):
    """Return the second argument only, respecting nested calls and indexes."""
    for call in re.finditer(r'\bDoScoreboardShow\s*\(', code):
        depth, start = 0, None
        for pos in range(call.end(), len(code)):
            token = code[pos]
            if token in '([{':
                depth += 1
            elif token == ')' and depth == 0:
                if start is not None:
                    yield call, start, pos
                break
            elif token in ')]}':
                depth -= 1
            elif token == ',' and not depth:
                start = pos + 1


def shifted_scoreboard(source):
    code = MASK.sub(lambda m: ' ' * len(m[0]), source)
    for call, start, stop in scoreboard_targets(code):
        if re.search(r'^\s*1\s*\+|\+\s*1\s*$', code[start:stop]):
            return call
    return None


def finish(source, *, indices=True):
    """Convert global calls, distinguishing legacy indices from round IDs."""
    def player_ref(arg):
        return player_expression(arg, indices)

    # Preserve string boundaries so whitespace patterns cannot eat arguments.
    code = MASK.sub(lambda m: ('@' if m[0].startswith('"') else ' ') * len(m[0]), source)
    changes = []
    expr = r'(?:\w+(?:\.\w+)*|(?:\w+->)?GetOwnerID\(\)|GetPlayerIDByIndex\(\w+(?:,\s*\w+)?\)|EvaluatePlayer\([\w., ]+\))'
    methods = dict(METHODS, SetPlayerZoomByViewRange='SetZoomByViewRange', SetPlayerZoom='SetZoom')
    pattern = r'(?<!->)(?<!~)(?<!\.)\b(' + '|'.join(methods) + r')\((' + expr + r')(\)|,\s*)'
    # Dynamic removal flags, broadcasts and computed plans require review.
    knowledge = (r'(?<!->)(?<!~)(?<!\.)\b(Get|Set)PlrKnowledge\(\s*(' + expr +
                 r')\s*,\s*(\w+(?:\.\w+)*)(?:\s*,\s*([^()]*?))?\s*\)')
    for match in re.finditer(knowledge, code):
        op, arg, plan, tail = match.groups()
        if arg in ('nil', 'NO_OWNER') or code[:match.start()].rstrip().endswith('func'):
            continue
        if MASK.search(source, match.start(), match.end()):
            continue
        if op == 'Set' and tail in (None, 'false', 'true'):
            method = 'RemoveKnowledge' if tail == 'true' else 'GiveKnowledge'
        elif op == 'Get' and plan == 'nil' and tail:
            method, plan = 'GetKnowledge', source[slice(*match.span(4))]
        elif op == 'Get' and plan != 'nil' and not tail:
            method = 'HasKnowledge'
        else:
            continue
        changes.append((*match.span(), f'{player_ref(arg)}->{method}({plan})'))
    for match in re.finditer(pattern, code):
        name, arg, sep = match.groups()
        if (arg in ('NO_OWNER', 'nil') or code[:match.start()].rstrip().endswith('func')
                or (arg == 'this.ID' and name in ('SetPlayerZoom', 'SetPlayerZoomByViewRange'))):
            continue
        if sep != ')':
            # Skip real whitespace only, preserving comments after the comma.
            end = match.start(3) + 1
            while end < len(source) and source[end].isspace():
                end += 1
        else:
            end = match.end()
        ref = player_ref(arg)
        replacement = ref + '->' + methods[name] + '('
        if sep == ')':
            replacement += ')'
        changes.append((match.start(), end, replacement))
    for match in re.finditer(r'(?<!->)\b(' + '|'.join(PROPERTIES) + r')\((' + expr + r')\)', code):
        changes.append((*match.span(), player_ref(match[2]) + '.' + PROPERTIES[match[1]]))
    for match in re.finditer(r'(?<!->)\bGetPlayerZoomLimits\((\w+)\)\.((?:Min|Max)(?:Width|Height|Value))\b', code):
        changes.append((*match.span(), f'{player_ref(match[1])}.ZoomLimit_{match[2]}'))
    for match in re.finditer(r'(?<!->)\bSetFoW\((\w+),\s*(\w+)\)', code):
        changes.append((*match.span(), f'{player_ref(match[2])}->SetFoW({match[1]})'))
    for match in re.finditer(r'(?<!->)\bGetTeam(Name|Color)\((\w+)\)', code):
        changes.append((*match.span(), f'GetTeamByID({match[2]}).{match[1]}'))
    for match in re.finditer(r'\bDoPlayerScore\((\w+),\s*(-?\w+)\)', code):
        changes.append((*match.span(), f'({player_ref(match[1])}.Score += {match[2]})'))
    for match in re.finditer(r'\bGetPlayerScoreGain\((\w+)\)', code):
        ref = player_ref(match[1])
        changes.append((*match.span(), f'({ref}.Score - {ref}.InitialScore)'))
    # The old lookup returned zero for missing players. A raw NO_OWNER
    # would address the last array entry. Keep the guard even outside indices.
    for match in re.finditer(r'(?<!->)\bGetPlayerID\((\w+)\)', code):
        ref = player_ref(match[1])
        changes.append((*match.span(), f'(({ref} && {ref}.ID) ?? 0)'))
    for match in re.finditer(r'\bGetPlayerByID(?=\()', code):
        changes.append((*match.span(), 'GetPlayer'))
    # Helper functions accept IDs as well as references. In particular,
    # turning a departed player's ID into nil would broadcast a message.
    for _, start, stop in scoreboard_targets(code):
        arg = code[start:stop]
        match = re.fullmatch(r'\s*(?:1\s*\+\s*(' + expr + r')|(' + expr + r')\s*\+\s*1)\s*', arg)
        if match:
            changes.append((start + len(arg) - len(arg.lstrip()), start + len(arg.rstrip()), match[1] or match[2]))
    limit = len(source)
    for start, stop, replacement in sorted(changes, reverse=True):
        if stop > limit:
            raise ValueError("Nested legacy calls require manual review")
        limit = start
        source = source[:start] + replacement + source[stop:]
    if re.search(r'(?<!->)\bGetPlayerID\s*\(', MASK.sub('', source)):
        raise ValueError("Complex GetPlayerID call. Guard missing players before indexing arrays.")
    if shifted_scoreboard(source):
        raise ValueError("DoScoreboardShow uses an unconverted +1 target. Pass the unshifted player ID.")
    return simplify_aliases(source)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path)
    parser.add_argument('--write', action='store_true', help='apply changes (default lists affected files)')
    parser.add_argument('--finish', action='store_true', help='only convert remaining ID-based global calls')
    args = parser.parse_args()
    if not args.finish:
        from migrate_players import main as migrate_pack
        raise SystemExit(migrate_pack([str(args.path)] + (['--write'] if args.write else []), scripts_only=True))
    for path in sorted(args.path.rglob('*.c')) if args.path.is_dir() else [args.path]:
        source = path.read_bytes().decode('utf-8', 'surrogateescape')
        try:
            result = finish(source, indices=False)
        except ValueError as exc:
            parser.error(f"{path}: {exc}")
        if result != source:
            print(path)
            if args.write:
                path.write_bytes(result.encode('utf-8', 'surrogateescape'))


if __name__ == '__main__':
    main()
