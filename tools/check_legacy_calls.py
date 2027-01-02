#!/usr/bin/env python3
"""Find references to deprecated C4Script globals in the shipped planet tree.

Check identifiers and literal callback names, including code in Schedule strings.
This is a source check, not name resolution. Computed names need runtime tests.
"""
from pathlib import Path
import re

from migrate_player_callbacks import METHODS, PROPERTIES, SPECIAL, shifted_scoreboard

PLANET = Path(__file__).resolve().parents[1] / "planet"
LEGACY = PLANET / "System.ocg/Legacy.c"
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|->~?|\w+|[^\s]', re.S)


MEMBER = {"->", "->~", "."}
ESCAPES = {r'\n': '\n', r'\r': '\r', r'\t': '\t', r'\"': '"', r'\\': '\\'}



def legacy_names():
    declarations = re.findall(r'^global func (\w+)\(', LEGACY.read_text(encoding="utf-8"), re.M)
    return set(METHODS) | set(PROPERTIES) | SPECIAL | {name for name in declarations if not name.startswith("LogLegacyWarning")}


def references(source, names):
    shifted = shifted_scoreboard(source)
    if shifted:
        yield shifted.start(), 'DoScoreboardShow with a shifted target'
    tokens = [m for m in TOKEN.finditer(source) if not m[0].startswith(("//", "/*"))]
    # Track the enclosing call and argument, including nested expressions.
    stack = []
    for i, match in enumerate(tokens):
        token = match[0]
        previous = tokens[i - 1][0] if i else None
        receiver = tokens[i - 2][0] if i >= 2 else None
        if token in ("(", "[", "{"):
            stack.append((previous if token == "(" else None, 0))
        elif stack and token in (")", "]", "}"):
            stack.pop()
        elif stack and token == ",":
            call, arg = stack.pop()
            stack.append((call, arg + 1))
        elif token.startswith('"') and stack:
            call, arg = stack[-1]
            literal = token[1:-1]
            if (call, arg) in {("Schedule", 0), ("Schedule", 1), ("eval", 0), ("Eval", 0)}:
                code = re.sub(r'\\.', lambda m: ESCAPES.get(m[0], m[0]), literal)
                # Report the source literal, not a line in the decoded script.
                for _, name in references(code, names):
                    yield match.start(), name
            elif (call, arg) in {("ScheduleCall", 1), ("ClearScheduleCall", 1), ("Call", 0)}:
                if call == "Call" and i >= 3 and tokens[i - 3][0] in MEMBER:
                    if i < 4 or tokens[i - 4][0] != "Global":
                        continue
                name = literal.lstrip("~")
                if name in names:
                    yield match.start(), name
        elif token in names:
            if previous in MEMBER and receiver != "Global":
                continue
            if previous == "func" and receiver != "global":
                continue
            if i + 1 < len(tokens) and tokens[i + 1][0] == "=" and previous in ("{", ","):
                continue
            yield match.start(), token


def main():
    names = legacy_names()
    if not names:
        raise SystemExit("No legacy declarations found")
    count = 0
    for path in sorted(PLANET.rglob("*.c")):
        if path == LEGACY:
            continue
        source = path.read_text(encoding="utf-8", errors="replace")
        for offset, name in references(source, names):
            line = source.count("\n", 0, offset) + 1
            print(f"{path.relative_to(PLANET.parent)}:{line}: legacy global {name}")
            count += 1
    print(f"{count} legacy references found")
    return int(count != 0)


if __name__ == "__main__":
    raise SystemExit(main())
