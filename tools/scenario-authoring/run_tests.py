#!/usr/bin/env python3
"""Isolated native scenario cases, with headless or graphical capture execution."""
import argparse
import json
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

REPO=Path(__file__).resolve().parents[2]
ERROR=re.compile(r'\bERROR:|\b[1-9]\d* errors\b|SA_TEST_FAIL|SA_SUITE_FAIL|FatalError',re.I)


def valid_png(path):
    """Verify chunks/CRCs and complete compressed scanline storage; no image libraries."""
    data=path.read_bytes()
    if data[:8]!=b'\x89PNG\r\n\x1a\n': return False
    offset=8;header=None;compressed=[]
    while offset+12<=len(data):
        size=struct.unpack_from('>I',data,offset)[0];end=offset+size+12
        if end>len(data):return False
        kind=data[offset+4:offset+8];payload=data[offset+8:end-4]
        if zlib.crc32(kind+payload)&0xffffffff!=struct.unpack_from('>I',data,end-4)[0]:return False
        if kind==b'IHDR':
            if header or offset!=8 or size!=13:return False
            header=struct.unpack('>IIBBBBB',payload)
            if not header[0] or not header[1]:return False
        if kind==b'IDAT':compressed.append(payload)
        if kind==b'IEND':
            if not header or not compressed or size or end!=len(data):return False
            # Engine screenshots are non-interlaced RGB/RGBA, 8 bits/channel.
            w,h,bits,color,compression,filtering,interlace=header
            if bits!=8 or color not in (2,6) or compression or filtering or interlace:return False
            try:
                raw=zlib.decompress(b''.join(compressed))
            except zlib.error:return False
            stride=1+w*(3 if color==2 else 4)
            return len(raw)==stride*h and all(raw[y*stride]<=4 for y in range(h))
        offset=end
    return False


def assess(text,code,mode,screenshot=None):
    problems=[]
    for marker in ('Game started.','SA_SUITE_START:','SA_TEST_PASS:','SA_SUITE_PASS','Engine shut down.'):
        if marker not in text: problems.append('Missing '+marker)
    if ERROR.search(text): problems.append('Engine or test failure in logs')
    # C4XRV_Completed=0 and C4XRV_Aborted=2 (normal quit without GameOver) are clean exits.
    if code not in (0,2):
        problems.append('Unexpected exit code '+str(code))
    if mode=='capture':
        if 'OCDEBUG_CAPTURE: mode=world ok=1' not in text: problems.append('Missing OCDEBUG_CAPTURE: mode=world ok=1')
        if not screenshot or not screenshot.is_file(): problems.append('Screenshot missing')
        elif not valid_png(screenshot): problems.append('Invalid or incomplete screenshot PNG')
    return problems


def run(args):
    source=args.scenario.resolve()
    if not source.is_dir() or source.suffix.lower()!='.ocs' or not (source/'Scenario.txt').is_file():
        raise ValueError('Use an unpacked .ocs containing Scenario.txt')
    context=args.context_root.resolve() if args.context_root else source
    if not source.is_relative_to(context): raise ValueError('Scenario must be inside --context-root')
    inherited=[p for p in source.parents if p.suffix.lower()=='.ocf']
    if inherited and not all(p==context or p.is_relative_to(context) for p in inherited):
        raise ValueError('Parent .ocf dependencies exist; set --context-root to the outermost required .ocf (or an ancestor)')
    if args.output.resolve().is_relative_to(context): raise ValueError('Output must be outside the copied context tree')
    if not 1<=args.timeout<=600: raise ValueError('Timeout must be 1..600 seconds')
    default=REPO/('build-authoring-headless/openclonk-server' if args.mode=='headless' else ('build/openclonk.app/Contents/MacOS/openclonk' if sys.platform=='darwin' else 'build/openclonk'))
    engine=(args.engine or default).resolve()
    if not engine.is_file(): raise ValueError('Engine missing: '+str(engine))
    if args.player and (not args.player.exists() or args.player.suffix.lower()!='.ocp'): raise ValueError('Invalid player profile')
    if any(p.is_symlink() for p in context.rglob('*')): raise ValueError('Copy context must not contain symlinks')
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=False)
    staged=out/context.name;shutil.copytree(context,staged)
    scenario=staged/source.relative_to(context)
    userdata=out/'userdata';userdata.mkdir()
    # System.ocg is opened before --data is processed. Use an isolated source copy.
    shutil.copytree(REPO/'planet/System.ocg',userdata/'System.ocg')
    config=out/'engine.config'
    config.write_text('[General]\nUserDataPath="'+str(userdata)+'"\nLanguageEx="US"\n[Graphics]\nWindowed=1\nResX=1024\nResY=768\n[Sound]\nMusic=0\nFEMusic=0\n')
    command=[str(engine),'--nonetwork','--config='+str(config),'--data='+str(REPO/'planet')]
    shot=out/'landscape.png'
    capture_frame=getattr(args,'capture_frame',60)
    command+=['--fullscreen',f'--debug-actions=f{capture_frame}:world:{shot};f{capture_frame+5}:quit'] if args.mode=='capture' else ['--editor']
    command.append(str(scenario))
    if args.player:
        profile=out/'TestPlayer.ocp'
        (shutil.copytree if args.player.is_dir() else shutil.copy2)(args.player,profile)
        command.append(str(profile))
    elif args.mode=='capture':
        profile=out/'TestPlayer.ocp'
        profile.mkdir()
        (profile/'Player.txt').write_text('[Player]\nName=Tester\n')
        command.append(str(profile))
    log=out/'engine.log';deadline=time.monotonic()+args.timeout;reason=None;closed=False
    with log.open('w') as stream:
        proc=subprocess.Popen(command,cwd=REPO,stdin=subprocess.PIPE,stdout=stream,stderr=subprocess.STDOUT)
        try:
            while proc.poll() is None:
                native=userdata/'OpenClonk.log'
                text=log.read_text(errors='replace')+(native.read_text(errors='replace') if native.exists() else '')
                if args.mode=='headless' and not closed and ('SA_SUITE_PASS' in text or ERROR.search(text)):
                    proc.stdin.close();closed=True
                if time.monotonic()>deadline:
                    reason='Timed out (no completed suite or shutdown)';proc.terminate()
                    try:proc.wait(timeout=5)
                    except subprocess.TimeoutExpired:proc.kill();proc.wait()
                    break
                time.sleep(.05)
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:proc.wait(timeout=5)
                except subprocess.TimeoutExpired:proc.kill();proc.wait()
            if not closed:proc.stdin.close()
    native=userdata/'OpenClonk.log'
    text=log.read_text(errors='replace')+(native.read_text(errors='replace') if native.exists() else '')
    problems=assess(text,proc.returncode,args.mode,shot)
    if reason:problems.append(reason)
    result=dict(success=not problems,mode=args.mode,source=str(source),scenario=str(scenario),command=command,exit_code=proc.returncode,problems=problems,passed_cases=sorted(set(re.findall(r'SA_TEST_PASS: ([^\r\n]+)',text))),log=str(log),screenshot=str(shot) if shot.exists() else None)
    (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('scenario',type=Path)
    p.add_argument('--mode',choices=['headless','capture'],default='headless')
    p.add_argument('--engine',type=Path)
    p.add_argument('--player',type=Path)
    p.add_argument('--context-root',type=Path,help='Copy inherited .ocf resources with the fixture')
    p.add_argument('--output',type=Path,required=True,help='New evidence directory, never overwritten')
    p.add_argument('--timeout',type=float,default=90)
    p.add_argument('--capture-frame',type=int,default=60,help='Game frame for landscape capture in capture mode (default 60)')
    args=p.parse_args()
    try:
        result=run(args);print(json.dumps(result,indent=2));return 0 if result['success'] else 1
    except (OSError,ValueError) as error:print(str(error),file=sys.stderr);return 2

if __name__=='__main__':sys.exit(main())
