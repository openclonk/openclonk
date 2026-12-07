#!/usr/bin/env python3
"""Check local Markdown link destinations in authoring rules and entry points."""
import re
import sys
from pathlib import Path
from urllib.parse import unquote
BASE=Path(__file__).resolve().parent
REPO=BASE.parents[1]
def check():
    errors=[]
    for path in [REPO/'AGENTS.md',*BASE.rglob('*.md')]:
        for destination in re.findall(r'\]\(([^)]+)\)',path.read_text(encoding='utf-8')):
            target=destination.strip('<>').split('#')[0]
            if not target or '://' in target or target.startswith('mailto:'):continue
            resolved=path.parent/unquote(target)
            if not resolved.exists():errors.append(f'{path.relative_to(REPO)}: {destination}')
    return errors
if __name__=='__main__':
    errors=check()
    print('\n'.join(errors) if errors else 'All local authoring links resolve.')
    sys.exit(bool(errors))
