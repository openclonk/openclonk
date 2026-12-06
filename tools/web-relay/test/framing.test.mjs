import assert from 'node:assert/strict';
import { test } from 'node:test';
import { MAX_FRAME_PAYLOAD, NativeFrameGuard } from '../framing.mjs';

test('little-endian frames survive every split and multiple frames per chunk', () => {
  const first = Buffer.from('ff0300000000ff11', 'hex');
  const second = Buffer.concat([Buffer.from('ff02010000', 'hex'), Buffer.alloc(258, 0xa5)]);
  const combined = Buffer.concat([first, second]);
  for (let at = 0; at <= combined.length; at++) {
    const guard = new NativeFrameGuard();
    const a = guard.push(combined.subarray(0, at));
    const b = guard.push(combined.subarray(at));
    assert.deepEqual(Buffer.concat([a, b]), combined, `split at byte ${at}`);
    assert.equal(guard.atBoundary, true);
  }
});

test('partial headers stay buffered and a partial payload is detected at EOF', () => {
  const guard = new NativeFrameGuard();
  assert.equal(guard.push(Buffer.from('ff03', 'hex')).length, 0);
  assert.equal(guard.atBoundary, false);
  assert.deepEqual(guard.push(Buffer.from('000000ab', 'hex')), Buffer.from('ff03000000ab', 'hex'));
  assert.equal(guard.atBoundary, false);
  assert.deepEqual(guard.push(Buffer.from('cdef', 'hex')), Buffer.from('cdef', 'hex'));
  assert.equal(guard.atBoundary, true);
});

test('marker, empty payload, byte-swapped length and oversized frames fail closed', () => {
  assert.throws(() => new NativeFrameGuard().push(Buffer.from('00', 'hex')), /marker/);
  assert.throws(() => new NativeFrameGuard().push(Buffer.from('ff00000000', 'hex')), /length/);
  assert.throws(() => new NativeFrameGuard().push(Buffer.from('ff00000001', 'hex')), /length/);
  const header = Buffer.from('ff00000000', 'hex');
  header.writeUInt32LE(MAX_FRAME_PAYLOAD, 1);
  assert.deepEqual(new NativeFrameGuard().push(header), header);
  header.writeUInt32LE(MAX_FRAME_PAYLOAD + 1, 1);
  assert.throws(() => new NativeFrameGuard().push(header), /length/);
});
