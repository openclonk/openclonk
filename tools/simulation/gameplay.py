# Distributed under the ISC license. See COPYING.
"""Frame-controlled standard gameplay using the local OpenClonk server."""
from contextlib import contextmanager
from pathlib import Path
import json
import os
import re
import subprocess
import sys
import tempfile

from openclonk import ROOT, _slot, _validate_limits

sys.path.insert(0, str(ROOT / 'tools'))
import oc_ctl


@contextmanager
def gameplay(scenario, seed=1, *, build=ROOT / 'build', timeout=30, frames=100000):
    """Start paused with an isolated Tester profile. Only run trusted content."""
    _validate_limits(seed, timeout, frames)
    # The server reads a signed int32 with strtol, including on Windows.
    signed_seed = seed if seed < 2**31 else seed - 2**32
    engine = Path(build) / ('openclonk-server.exe' if os.name == 'nt' else 'openclonk-server')
    if not _slot.acquire(blocking=False):
        raise RuntimeError('Close the active simulation first')
    try:
        with tempfile.TemporaryDirectory(prefix='oc-game-') as directory:
            args = oc_ctl.build_parser().parse_args([
                '--session', str(Path(directory) / 'session'), 'start',
                '--mode', 'headless', '--paused', '--unthrottled',
                '--engine', str(engine), '--wait-ready', str(timeout),
                '--seed', str(signed_seed), str(ROOT / 'planet' / scenario)])
            proc, info = oc_ctl.start_session(args, stdin=subprocess.PIPE)
            world = _Gameplay(info, timeout, frames, seed)
            try:
                if not info['status']['paused'] or info['status']['frame'] != 0:
                    raise RuntimeError('Server did not start paused at frame zero')
                yield world
            finally:
                world._shutdown(proc)
    finally:
        _slot.release()


def _int(value):
    if type(value) is not int or not -(2**31) < value < 2**31:
        raise ValueError('Expected a C4Script integer')
    return value


def _definition(name):
    if not isinstance(name, str) or not re.fullmatch('[A-Za-z_][A-Za-z_0-9]*', name):
        raise ValueError('Expected a definition identifier')
    return name


class _Gameplay:
    def __init__(self, info, timeout, frames, seed):
        self.seed = seed
        self._socket = info['socket']
        self._log = Path(info['log'])
        self._timeout = timeout
        self.remaining = frames
        self.frame = 0

    def _shutdown(self, proc):
        try:
            if proc.poll() is None:
                self._request('quit')
            code = proc.wait(timeout=self._timeout)
            if code != 2:  # C4XRV_Aborted on deliberate quit
                raise RuntimeError(f'Server exited with code {code}\n{self.log[-2000:]}')
        finally:
            self._socket = None
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            proc.stdin.close()

    @property
    def log(self):
        return self._log.read_text(encoding='utf-8', errors='replace')

    def _request(self, cmd, **args):
        if self._socket is None:
            raise RuntimeError('Simulation is closed')
        reply = oc_ctl.send_command(self._socket, dict(cmd=cmd, **args), timeout=self._timeout)
        if not reply.get('ok'):
            raise RuntimeError(f'{cmd} failed: {reply}\n{self.log[-1000:]}')
        return reply

    def step(self, count=1):
        if type(count) is not int or not 1 <= count <= self.remaining:
            raise ValueError('Expected a positive step within the frame budget')
        self.remaining -= count
        reply = self._request('step', frames=count)
        if not reply['paused'] or reply['frame'] != self.frame + count:
            raise RuntimeError(f'Incomplete step: {reply}')
        self.frame = reply['frame']

    def reload(self):
        """Restart this scenario at frame zero without replenishing the frame budget."""
        reply = self._request('reload', kind='scenario', paused=True)
        if reply.get('errors') or not reply['paused'] or reply['frame'] != 0:
            raise RuntimeError(f'Could not reset scenario: {reply}')
        self.frame = 0

    def script(self, code):
        """Evaluate trusted global C4Script. Complex values use engine display text."""
        return self._request('eval', code=code)['value']

    def scripts(self, *codes):
        """Send ordered same-frame evaluations together. Errors do not roll back later calls."""
        if self._socket is None:
            raise RuntimeError('Simulation is closed')
        if not codes or any(not isinstance(code, str) or not code.strip() for code in codes):
            raise ValueError('Expected non-empty C4Script strings')
        payload = b''.join(json.dumps(dict(cmd='eval', code=code)).encode() + b'\n'
                           for code in codes)
        if len(payload) > 1024 * 1024:
            raise ValueError('Group exceeds the control socket input limit')
        with oc_ctl._connect_socket(self._socket, self._timeout) as sock:
            sock.sendall(payload)
            with sock.makefile('rb') as stream:
                replies = []
                for index in range(len(codes)):
                    line = stream.readline()
                    if not line:
                        raise RuntimeError(f'Connection closed before script {index + 1} replied')
                    replies.append(json.loads(line))
        for index, reply in enumerate(replies, 1):
            if not reply.get('ok') or reply.get('frame') != self.frame:
                raise RuntimeError(f'Script {index} failed at frame {self.frame}: {reply}')
        return tuple(reply['value'] for reply in replies)

    def _number(self, expression):
        result = self.script(expression)
        if type(result) is not int:
            raise RuntimeError(f'Expected an integer from {expression}, got {result!r}')
        return result

    def user(self):
        """Return the initial user once the profile has joined."""
        player = self._number('GetPlayerByIndex(0, C4PT_User)')
        if player < 0:
            raise RuntimeError('No user has joined yet')
        return player

    def join(self, name, color=0x1122ff):
        """Queue a script player and advance three frames for the native join."""
        if not isinstance(name, str) or not re.fullmatch('[A-Za-z0-9_]{1,20}', name):
            raise ValueError('Use a short alphanumeric player name')
        if self.remaining < 3 or not 0 <= _int(color) <= 0xffffff:
            raise ValueError('Joining needs three frames and an RGB color')
        lookup = f'GetPlayerByName("{name}")'
        if self._number(lookup) != -1:
            raise ValueError('Player name already in use')
        if not self.script(f'CreateScriptPlayer("{name}", {color}, nil, CSPF_NoEliminationCheck)'):
            raise RuntimeError('Player join rejected')
        self.step(3)
        player = self._number(lookup)
        if player == -1:
            raise RuntimeError('Player did not join within three frames')
        return player

    def crew(self, player, index=0):
        return self._number(f'GetCrew({_int(player)}, {_int(index)})->ObjectNumber()')

    def position(self, obj):
        coords = self.scripts(f'Object({_int(obj)})->GetX()', f'Object({obj})->GetY()')
        if any(type(value) is not int for value in coords):
            raise RuntimeError(f'Invalid position for object {obj}: {coords}')
        return coords

    def is_alive(self, obj):
        return bool(self.script(f'Object({_int(obj)}) && Object({obj})->GetAlive()'))

    def energy(self, obj):
        return self._number(f'Object({_int(obj)})->GetEnergy()')

    def move_to(self, obj, x, y):
        return self.script(f'Object({_int(obj)})->SetCommand("MoveTo", nil, {_int(x)}, {_int(y)})')

    def give(self, obj, definition):
        return self._number(f'Object({_int(obj)})->CreateContents({_definition(definition)})->ObjectNumber()')

    def has_item(self, obj, definition):
        return self.script(f'Object({_int(obj)})->FindContents({_definition(definition)}) != nil')

    def use(self, obj, item, x, y, *, phase='single'):
        """Invoke a carried item's use callback with relative aim."""
        callbacks = {'single': 'ControlUse', 'start': 'ControlUseStart',
                     'hold': 'ControlUseHolding', 'stop': 'ControlUseStop'}
        if phase not in callbacks:
            raise ValueError('Unknown use phase')
        check = 'if (tool->~RejectUse(actor)) return false; ' if phase in ('single', 'start') else ''
        return self.script(
            f'var actor = Object({_int(obj)}), tool = Object({_int(item)}); '
            'if (!actor || !tool || tool->Contained() != actor) return false; '
            f'{check}return tool->{callbacks[phase]}(actor, {_int(x)}, {_int(y)});')
