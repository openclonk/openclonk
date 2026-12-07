#!/usr/bin/env python3
"""Fast unpacked-scenario structural checks and optional real C4Script preparse.

Standard library only. Does not start OpenClonk, link scripts, or execute code.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import re
import struct
import subprocess

REPO = Path(__file__).resolve().parents[2]


def read_ini(path):
    """Read C4-style section/key files without rejecting repeated sections/keys."""
    data = {}; section = ''; issues = []
    for number, raw in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith(('#', ';', '//')):
            continue
        if line.startswith('[') and line.endswith(']'):
            section = line[1:-1]; data.setdefault(section, {})
        elif '=' in line and section:
            key, value = line.split('=', 1)
            data[section][key.strip()] = value.strip()
        else:
            issues.append(f'{path.name}:{number}: expected [section] or key=value')
    return data, issues


def read_bitmap(path):
    """Validate uncompressed Windows 8-bit BMP and read only actual pixel indices."""
    raw = path.read_bytes()
    if len(raw) < 54 or raw[:2] != b'BM':
        raise ValueError('not a Windows BMP header')
    offset = struct.unpack_from('<I', raw, 10)[0]
    header = struct.unpack_from('<I', raw, 14)[0]
    width, height, planes, bits, compression = struct.unpack_from('<iiHHI', raw, 18)
    if header < 40 or 14 + header > len(raw):
        raise ValueError('unsupported or truncated DIB header (need BITMAPINFOHEADER or later)')
    if width <= 0 or height == 0 or planes != 1:
        raise ValueError('invalid dimensions or plane count')
    if bits != 8:
        raise ValueError(f'expected indexed 8-bit BMP, found {bits}-bit')
    if compression != 0:
        return {'width': width, 'height': abs(height), 'indices': None,
                'warning': f'compression {compression}: pixel validation skipped; use uncompressed BMP for this checker'}
    colors = struct.unpack_from('<I', raw, 46)[0] or 256
    if colors > 256 or offset < 14 + header + colors * 4 or offset > len(raw):
        raise ValueError('missing/truncated color table or invalid pixel offset')
    stride = (width + 3) & ~3
    if offset + stride * abs(height) > len(raw):
        raise ValueError('truncated pixel data')
    indices = set()
    for row in range(abs(height)):
        indices.update(raw[offset + row * stride:offset + row * stride + width])
    if indices and max(indices) >= colors:
        raise ValueError('pixel index exceeds the BMP color table')
    return {'width': width, 'height': abs(height), 'indices': sorted(indices)}


def syntax_check(path, binary, timeout=10):
    # RunFile searches its working group; absolute filenames are not portable here.
    result = subprocess.run([str(Path(binary).resolve()), '--check', path.name],
                            cwd=path.parent, capture_output=True, text=True, timeout=timeout)
    output = result.stdout + result.stderr
    # This checkout clears ScriptEngine before returning errCnt, so errors may exit 0.
    failed = result.returncode != 0 or re.search(r'\bERROR\s*:|\bFatalError\b', output, re.I) is not None
    return {'path': str(path), 'passed': not failed, 'exit_code': result.returncode,
            'diagnostics': output.strip()}


def check(target, repo=REPO, syntax=False, binary=None, texmap=None):
    target = Path(target).resolve(); repo = Path(repo).resolve()
    result = {'target': str(target), 'errors': [], 'warnings': [], 'bitmaps': {}, 'scripts': [],
              'scope': 'Structural validation only; no script linking, object resolution, or game execution.'}
    def error(message): result['errors'].append(message)
    def warning(message): result['warnings'].append(message)
    if target.is_file() and target.suffix.lower() == '.c':
        if not syntax:
            error('A single .c file requires --syntax.')
        scripts = [target]
    elif target.is_dir() and target.suffix.lower() in ('.ocs', '.ocd'):
        scripts = sorted(target.rglob('*.c'))
        for group in target.rglob('*'):
            if group.is_file() and group.suffix.lower() in ('.ocd', '.ocg', '.ocf'):
                warning(f'{group.relative_to(target)}: packed dependency not inspected')
        if target.suffix.lower() == '.ocs':
            core = target / 'Scenario.txt'
            if not core.is_file():
                error('Missing Scenario.txt')
            else:
                try:
                    data, issues = read_ini(core); result['errors'].extend(issues)
                    if 'Head' not in data: warning('Scenario.txt lacks [Head]; engine defaults apply (valid for minimal scenarios)')
                    for key, value in data.get('Definitions', {}).items():
                        if not re.fullmatch(r'Definition\d+', key): continue
                        group = value.strip('"').replace('\\', '/')
                        locations = [repo / 'planet' / group, *(p / group for p in [target, *target.parents])]
                        if not any(p.exists() for p in locations):
                            warning(f'{key}={value}: definition group not found locally; may require installed game data')
                except (UnicodeError, OSError) as exc: error(f'Scenario.txt: {exc}')
            names = ['Map.bmp', 'MapFg.bmp', 'MapBg.bmp']
            for name in names:
                path = target / name
                if path.is_file():
                    try:
                        info = read_bitmap(path); result['bitmaps'][name] = info
                        if info.get('warning'): warning(f'{name}: {info["warning"]}')
                    except (OSError, ValueError, struct.error) as exc: error(f'{name}: {exc}')
            if (target/'MapBg.bmp').exists() and not (target/'MapFg.bmp').exists():
                warning('MapBg.bmp has no MapFg.bmp; it is not a standalone map input.')
            if (target/'Map.bmp').exists() and (target/'MapFg.bmp').exists():
                warning('Both Map.bmp and MapFg.bmp exist; the engine tries legacy Map.bmp first.')
            if 'MapFg.bmp' in result['bitmaps'] and 'MapBg.bmp' in result['bitmaps']:
                a, b = result['bitmaps']['MapFg.bmp'], result['bitmaps']['MapBg.bmp']
                if (a['width'],a['height']) != (b['width'],b['height']): error('MapFg.bmp and MapBg.bmp dimensions differ')
            # Map.c may intentionally modify a bitmap. No source-exclusivity rule.
            if not any((target/n).exists() for n in ['Map.bmp','MapFg.bmp','Map.c','Landscape.txt','Landscape.bmp']):
                warning('No explicit map source; engine may generate the default landscape from Scenario.txt.')
            texmap_names = ('TexMap.txt', 'TEXMAP.TXT')
            candidates = [p/'Material.ocg'/name for p in [target,*target.parents] if p == target or p.suffix.lower()=='.ocf' for name in texmap_names]
            stock_texmaps = [repo/'planet/Material.ocg'/name for name in texmap_names]
            selected = Path(texmap).resolve() if texmap else next((p for p in (*candidates, *stock_texmaps) if p.is_file()), repo/'planet/Material.ocg/TexMap.txt')
            result['texmap'] = str(selected)
            if selected.is_file():
                indices = {0}
                try:
                    texture_lines = selected.read_text().splitlines()
                except (UnicodeError, OSError) as exc:
                    error(f'{selected}: {exc}')
                    texture_lines = []
                for line in texture_lines:
                    match = re.match(r'^\s*(\d+)\s*=', line)
                    if match: indices.add(int(match[1]))
                for name, info in result['bitmaps'].items():
                    if info['indices'] is None: continue
                    used = set(info['indices'])
                    if name == 'Map.bmp': used = {i & 127 for i in used}
                    missing = sorted(used - indices)
                    if missing: warning(f'{name}: indices {missing} absent from selected TexMap; script-added mappings/material inheritance need engine verification')
            else: warning(f'TexMap not found: {selected}; index mapping not checked')
        definitions = [target] if target.suffix.lower()=='.ocd' else []
        definitions += sorted(p for p in target.rglob('*.ocd') if p.is_dir())
        seen = {}
        for directory in definitions:
            core = directory/'DefCore.txt'
            if not core.is_file():
                # Native .ocd category folders legitimately contain only other definitions.
                if not any(directory.rglob('DefCore.txt')): warning(f'{directory.relative_to(target)}: no DefCore.txt or nested definitions')
                continue
            try:
                data, issues = read_ini(core); result['errors'].extend(f'{directory.name}: {i}' for i in issues)
                definition = data.get('DefCore', {}).get('id')
                if not definition: error(f'{core}: missing [DefCore] id')
                elif definition in seen: warning(f'Duplicate local definition id {definition}: {seen[definition]} and {core}; verify intended override order')
                else: seen[definition] = str(core)
            except (UnicodeError, OSError) as exc: error(f'{core}: {exc}')
    else:
        error('Expected an unpacked .ocs/.ocd directory, or a .c file with --syntax. Packed groups are not opened.')
        scripts = []
    if syntax:
        binary = Path(binary) if binary else repo/'build/c4script'
        result['scope'] += ' C4Script --check validates grammar only; it does not link or execute.'
        if not binary.is_file(): error(f'c4script unavailable: {binary}; build with cmake --build build --target c4script')
        else:
            for script in scripts:
                try:
                    info = syntax_check(script,binary); result['scripts'].append(info)
                    if not info['passed']: error(f'Script syntax failed: {script}')
                except (OSError, subprocess.TimeoutExpired) as exc: error(f'{script}: syntax checker failed: {exc}')
    result['passed'] = not result['errors']
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target',type=Path)
    parser.add_argument('--syntax',action='store_true',help='Use c4script --check on every .c file; no execution/linking')
    parser.add_argument('--c4script',type=Path,help='Standalone c4script binary (default build/c4script)')
    parser.add_argument('--repo',type=Path,default=REPO)
    parser.add_argument('--texmap',type=Path,help='Explicit effective TexMap.txt for custom dependency arrangements')
    parser.add_argument('--json',action='store_true')
    args = parser.parse_args()
    result = check(args.target,args.repo,args.syntax,args.c4script,args.texmap)
    if args.json: print(json.dumps(result,indent=2))
    else:
        print(('PASS' if result['passed'] else 'FAIL')+': '+result['target'])
        print(result['scope'])
        for label in ('errors','warnings'):
            for message in result[label]: print(label.upper()+': '+message)
        for script in result['scripts']:
            if script['diagnostics']: print(script['path']+'\n'+script['diagnostics'])
        if args.syntax: print(f'Parsed {len(result["scripts"])} script files.')
    return 0 if result['passed'] else 1

if __name__ == '__main__': raise SystemExit(main())
