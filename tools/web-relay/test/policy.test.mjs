import assert from 'node:assert/strict';
import { test } from 'node:test';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import {
  compileRooms, createAdmission, GRANT_TTL, grantFromProtocols, issueGrant, MAX_SESSIONS, PROTOCOL, roomFromPath, TokenBucket,
} from '../policy.mjs';
import { startRelay } from '../relay.mjs';

const firstOrigin = 'https://play.example.test';
const secondOrigin = 'https://other.example.test:9443';
const key = Buffer.alloc(32, 0x58);
const now = 1800000000;
const room = (host, port) => ({ target: { host, port }, origins: [firstOrigin, secondOrigin], maxPlayers: 1 });
const rooms = () => compileRooms({ alpha: room('127.0.0.1', 11112), beta: room('192.168.1.2', 11112) });
const grant = (roomId = 'alpha', playerId = 'player', origin = firstOrigin, issuedAt = now) =>
  issueGrant(key, { roomId, playerId, origin }, issuedAt);

test('startup requires both opt-ins, and the starter config is disabled', async () => {
  const cwd = fileURLToPath(new URL('..', import.meta.url));
  const unset = spawnSync(process.execPath, ['cli.mjs', '--config', 'absent.json'], { cwd, encoding: 'utf8', timeout: 3000 });
  assert.equal(unset.status, 0, unset.stderr);
  assert.match(unset.stdout, /relay is disabled/);
  const configOff = spawnSync(process.execPath, ['cli.mjs', '--enable', '--config', 'relay.example.json'], {
    cwd, encoding: 'utf8', timeout: 3000,
  });
  assert.equal(configOff.status, 0, configOff.stderr);
  assert.match(configOff.stdout, /relay is disabled in config/);
  await assert.rejects(startRelay({ enabled: false }), /disabled/);
  await assert.rejects(startRelay({ enabled: true, port: 0 }), /TLS/);
});

test('targets are distinct literal private IPv4 endpoints with exact HTTPS origins', () => {
  for (const host of ['8.8.8.8', 'localhost', '0.0.0.0', '169.254.169.254', '172.32.0.1', '::ffff:127.0.0.1']) {
    assert.throws(() => compileRooms({ alpha: room(host, 11112) }), /private or loopback IPv4/);
  }
  assert.throws(() => compileRooms({ alpha: room('10.0.0.1', 0) }), /TCP port/);
  assert.throws(() => compileRooms({ a: room('10.0.0.1', 1), b: room('10.0.0.1', 1) }), /distinct/);
  for (const origin of ['*', 'null', 'http://play.example.test', `${firstOrigin}/`, `${firstOrigin}/path`]) {
    const config = { ...room('172.16.0.1', 11112), origins: [origin] };
    assert.throws(() => compileRooms({ alpha: config }), /exact HTTPS origins/);
  }
  assert.equal(rooms().size, 2);
});

test('route and protocol accept only a literal room and the designated grant offer', () => {
  const token = grant();
  assert.equal(roomFromPath('/rooms/alpha'), 'alpha');
  for (const path of ['/rooms/%61lpha', '/rooms/alpha/', '/rooms/alpha?target=localhost', '//rooms/alpha', '/rooms/../alpha']) {
    assert.equal(roomFromPath(path), undefined);
  }
  assert.equal(grantFromProtocols(`${PROTOCOL}, grant.${token}`), token);
  assert.equal(grantFromProtocols(`${PROTOCOL},grant.${token}`), token);
  assert.equal(grantFromProtocols(`grant.${token}`), undefined);
  assert.equal(grantFromProtocols(`${PROTOCOL}, grant.${token}, extra`), undefined);
});

test('admission verifies signatures, scope, and the grant time window before reserving', () => {
  const admit = createAdmission(rooms(), key);
  const token = grant();
  const [payload, signature] = token.split('.');
  const altered = (signature[0] === 'A' ? 'B' : 'A') + signature.slice(1);
  assert.deepEqual(admit('missing', firstOrigin, token, now), { status: 404 });
  assert.deepEqual(admit('alpha', undefined, token, now), { status: 403 });
  assert.deepEqual(admit('alpha', 'https://unlisted.example.test', token, now), { status: 403 });
  assert.deepEqual(admit('alpha', secondOrigin, token, now), { status: 401 });
  assert.deepEqual(admit('beta', firstOrigin, token, now), { status: 401 });
  assert.deepEqual(admit('alpha', firstOrigin, undefined, now), { status: 401 });
  assert.deepEqual(admit('alpha', firstOrigin, `${payload}.${altered}`, now), { status: 401 });
  assert.deepEqual(admit('alpha', firstOrigin, token, now - 1), { status: 401 });
  assert.deepEqual(admit('alpha', firstOrigin, token, now + GRANT_TTL), { status: 401 });
  const accepted = admit('alpha', firstOrigin, grant('alpha', 'player', firstOrigin, now + 1), now + GRANT_TTL);
  assert.deepEqual(accepted.target, { host: '127.0.0.1', port: 11112 });
  accepted.release();
});

test('single-use grants and room caps include pending admissions, with room-scoped players', () => {
  const admit = createAdmission(rooms(), key);
  const token = grant();
  const alpha = admit('alpha', firstOrigin, token, now);
  const beta = admit('beta', firstOrigin, grant('beta'), now);
  assert.notDeepEqual(alpha.target, beta.target);
  assert.deepEqual(admit('alpha', firstOrigin, token, now), { status: 401 });
  const nextAlpha = grant();
  assert.deepEqual(admit('alpha', firstOrigin, nextAlpha, now), { status: 429 });
  assert.deepEqual(admit('alpha', firstOrigin, grant('alpha', 'other-player'), now), { status: 429 });
  alpha.release();
  const replacement = admit('alpha', firstOrigin, nextAlpha, now);
  assert.ok(replacement.target);
  alpha.release();
  assert.deepEqual(admit('alpha', firstOrigin, grant(), now), { status: 429 });
  replacement.release();
  beta.release();
  assert.deepEqual(admit('alpha', firstOrigin, token, now), { status: 401 });
});

test('a second grant for the same player cannot take another slot in a room', () => {
  const config = { ...room('127.0.0.1', 11112), maxPlayers: 2 };
  const admit = createAdmission(compileRooms({ alpha: config }), key);
  const first = admit('alpha', firstOrigin, grant(), now);
  assert.deepEqual(admit('alpha', firstOrigin, grant(), now), { status: 429 });
  const second = admit('alpha', firstOrigin, grant('alpha', 'other-player'), now);
  assert.ok(second.target);
  first.release();
  second.release();
});

test('room slots share a process-wide cap and release restores one slot', () => {
  const config = Object.fromEntries(['alpha', 'beta', 'gamma'].map((id, index) => [
    id, { ...room('127.0.0.1', 11112 + index), maxPlayers: 16 },
  ]));
  const admit = createAdmission(compileRooms(config), key);
  const reservations = [];
  for (let i = 0; i < MAX_SESSIONS; i++) {
    const id = i < 16 ? 'alpha' : 'beta';
    const admission = admit(id, firstOrigin, grant(id, `player-${i}`), now);
    assert.ok(admission.target);
    reservations.push(admission);
  }
  const token = grant('gamma');
  assert.deepEqual(admit('gamma', firstOrigin, token, now), { status: 429 });
  reservations.pop().release();
  const replacement = admit('gamma', firstOrigin, token, now);
  assert.ok(replacement.target);
  replacement.release();
  for (const reservation of reservations) reservation.release();
});

test('rate budgets cap bursts and refill using elapsed monotonic time', () => {
  let time = 0;
  const budget = new TokenBucket(4, 8, () => time);
  assert.equal(budget.take(8), true);
  assert.equal(budget.take(1), false);
  time = 250;
  assert.equal(budget.take(1), true);
  time = 10000;
  assert.equal(budget.take(9), false);
  assert.equal(budget.take(8), true);
});
