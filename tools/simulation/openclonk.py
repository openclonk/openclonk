# Distributed under the ISC license. See COPYING.
"""Serial Python interface to the standalone OpenClonk simulation."""
import json
import math
import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
from threading import Lock, Thread

ROOT = Path(__file__).resolve().parents[2]
_slot = Lock()


def _validate_limits(seed, timeout, frames):
    if not math.isfinite(timeout) or not 0 < timeout <= 300:
        raise ValueError('timeout must be in (0, 300] seconds')
    if type(frames) is not int or not 0 < frames <= 100000:
        raise ValueError('frame budget must be in [1, 100000]')
    if type(seed) is not int or not 0 <= seed < 2**32:
        raise ValueError('invalid seed')


def _read(stream, replies):
    try:
        for line in stream:
            replies.put(line.rstrip('\r\n'))
    finally:
        replies.put(None)


class Simulation:
    """One trusted scenario in a private worker. Always use as a context manager."""

    def __init__(self, scenario, seed=1, *, build=ROOT / 'build', planet=ROOT / 'planet',
                 timeout=30, frames=100000):
        _validate_limits(seed, timeout, frames)
        self.timeout = timeout
        self.remaining = frames
        self._proc = None
        self._replies = Queue()
        exe = Path(build).resolve() / ('simulation-worker.exe' if os.name == 'nt' else 'simulation-worker')
        planet = Path(planet).resolve()
        if not _slot.acquire(blocking=False):
            raise RuntimeError('Close the active simulation first')
        try:
            self._proc = subprocess.Popen(
                [str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                text=True, encoding='utf-8', errors='replace',
                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        except BaseException:
            _slot.release()
            raise
        try:
            self._reader = Thread(target=_read, args=(self._proc.stdout, self._replies), daemon=True)
            self._reader.start()
            self._call('load', str(planet / scenario), str(planet / 'Material.ocg'), seed)
        except BaseException:
            self._shutdown(abort=True)
            raise

    def _call(self, op, *args):
        if self._proc is None:
            raise RuntimeError('Simulation is closed')
        if any(type(arg) not in (str, int) or
               (isinstance(arg, str) and any(ord(c) < 32 for c in arg)) for arg in args):
            raise ValueError('Expected integers or strings without control characters')
        request = ' '.join([op] + [json.dumps(a, ensure_ascii=False) for a in args])
        if len(request.encode()) > 8192:
            raise ValueError('Request too large')
        try:
            self._proc.stdin.write(request + '\n')
            self._proc.stdin.flush()
            reply = self._replies.get(timeout=self.timeout)
        except Empty:
            self._shutdown(abort=True)
            raise TimeoutError(op) from None
        if reply is None:
            raise RuntimeError(f'Worker exited during {op} (code {self._proc.poll()})')
        if not reply.startswith('OK '):
            raise RuntimeError(f'{op} failed: {reply}')
        return reply[3:]

    def close(self):
        self._shutdown(abort=False)

    def _shutdown(self, abort):
        proc, self._proc = self._proc, None
        if proc is None:
            return
        try:
            try:
                if abort:
                    proc.kill()
                proc.stdin.close()
                code = proc.wait(timeout=None if abort else self.timeout)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise TimeoutError('Worker shutdown timed out') from None
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            if self._reader.ident is not None:
                self._reader.join()
            proc.stdout.close()
            _slot.release()
        if code and not abort:
            raise RuntimeError(f'Worker exit code {code}')

    def __enter__(self):
        return self

    def __exit__(self, kind, value, trace):
        self.close()

    def step(self, count=1):
        """Advance the world and return native stepping time in nanoseconds."""
        if type(count) is not int or not 0 <= count <= self.remaining:
            raise ValueError('Frame budget exceeded')
        self.remaining -= count
        return int(self._call('step', count))

    def save(self):
        self._call('save')

    def restore(self):
        self._call('restore')

    def digest(self):
        return self._call('digest')

    def join(self, name, color=0x1122ff):
        return int(self._call('join', name, color))

    def spawn(self, definition, x, y, owner=-1):
        return int(self._call('spawn', definition, x, y, owner))

    def crew(self, player, index=0):
        return int(self._call('crew', player, index))

    def recruit(self, player, obj):
        return bool(int(self._call('recruit', player, obj)))

    def enter(self, obj, container):
        return bool(int(self._call('enter', obj, container)))

    def container(self, obj):
        return int(self._call('container', obj))

    def move_to(self, obj, x, y):
        return bool(int(self._call('move', obj, x, y)))

    def position(self, obj):
        return tuple(map(int, self._call('position', obj).split()))

    def material(self, x, y):
        return self._call('material', x, y)

    def paint(self, x, y, material):
        return bool(int(self._call('paint', x, y, material)))

    @property
    def size(self):
        return tuple(map(int, self._call('size').split()))

    @property
    def particles(self):
        return int(self._call('particles'))

    @property
    def objects(self):
        return int(self._call('objects'))
