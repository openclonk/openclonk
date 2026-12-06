import { createHmac, randomBytes, timingSafeEqual } from 'node:crypto';
import { isIPv4 } from 'node:net';

export const PROTOCOL = 'oc-tcp-v1';
export const GRANT_TTL = 60; // seconds
export const MAX_SESSIONS = 32;
const MAX_SPENT_GRANTS = 4096;
const idPattern = /^[A-Za-z0-9_-]{1,48}$/;
const tokenPattern = /^[A-Za-z0-9_-]{1,768}\.[A-Za-z0-9_-]{43}$/;

function isPrivateIPv4(host) {
  if (!isIPv4(host)) return false;
  const [a, b] = host.split('.').map(Number);
  return a === 127 || a === 10 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168);
}

function isHttpsOrigin(value) {
  if (typeof value !== 'string' || value.length > 255) return false;
  const url = URL.parse(value);
  return url?.protocol === 'https:' && url.origin === value;
}

export function compileRooms(config) {
  if (!config || typeof config !== 'object' || Array.isArray(config)) {
    throw new Error('rooms must be an object');
  }
  const entries = Object.entries(config);
  if (entries.length < 1 || entries.length > 16) throw new Error('configure 1 to 16 rooms');

  const rooms = new Map();
  const targets = new Set();
  for (const [roomId, room] of entries) {
    if (!idPattern.test(roomId)) throw new Error('invalid room ID');
    const { host, port } = room?.target ?? {};
    if (!isPrivateIPv4(host) || !Number.isInteger(port) || port < 1 || port > 65535) {
      throw new Error(`room ${roomId} needs a private or loopback IPv4 target and a TCP port`);
    }
    const target = `${host}:${port}`;
    if (targets.has(target)) throw new Error('rooms must use distinct TCP targets');
    targets.add(target);

    const { origins, maxPlayers } = room;
    if (!Array.isArray(origins) || origins.length < 1 || origins.length > 8 || !origins.every(isHttpsOrigin)) {
      throw new Error(`room ${roomId} needs 1 to 8 exact HTTPS origins`);
    }
    if (!Number.isInteger(maxPlayers) || maxPlayers < 1 || maxPlayers > 16) {
      throw new Error(`room ${roomId} needs a maxPlayers value from 1 to 16`);
    }
    rooms.set(roomId, { target: { host, port }, origins: new Set(origins), maxPlayers });
  }
  return rooms;
}

function sign(key, payload) {
  return createHmac('sha256', key).update(`${PROTOCOL}.${payload}`).digest();
}

export function issueGrant(key, { roomId, playerId, origin }, now = Math.floor(Date.now() / 1000)) {
  if (typeof roomId !== 'string' || !idPattern.test(roomId) ||
      typeof playerId !== 'string' || !idPattern.test(playerId) || !isHttpsOrigin(origin)) {
    throw new Error('invalid room, player, or origin for join grant');
  }
  const claims = [roomId, playerId, origin, now, now + GRANT_TTL, randomBytes(16).toString('base64url')];
  const payload = Buffer.from(JSON.stringify(claims)).toString('base64url');
  return `${payload}.${sign(key, payload).toString('base64url')}`;
}

function verifyGrant(key, token, roomId, origin, now) {
  if (typeof token !== 'string' || !tokenPattern.test(token)) return;
  const [payload, signature] = token.split('.');
  const mac = Buffer.from(signature, 'base64url');
  if (!timingSafeEqual(mac, sign(key, payload)) || mac.toString('base64url') !== signature) return;

  let claims;
  try {
    claims = JSON.parse(Buffer.from(payload, 'base64url').toString('utf8'));
  } catch {
    return;
  }
  if (!Array.isArray(claims) || claims.length !== 6) return;
  const [room, player, grantOrigin, issuedAt, expiresAt, nonce] = claims;
  if (room !== roomId || grantOrigin !== origin || typeof player !== 'string' || !idPattern.test(player) ||
      !Number.isSafeInteger(issuedAt) || !Number.isSafeInteger(expiresAt) ||
      issuedAt > now || expiresAt <= now || expiresAt <= issuedAt || expiresAt - issuedAt > GRANT_TTL ||
      typeof nonce !== 'string' || !/^[A-Za-z0-9_-]{22}$/.test(nonce)) return;
  return { player, expiresAt, nonce };
}

export function createAdmission(rooms, key) {
  const spent = new Map();
  const occupants = new Map([...rooms.keys()].map(roomId => [roomId, new Set()]));
  let active = 0;

  return function admit(roomId, origin, token, now = Math.floor(Date.now() / 1000)) {
    const room = rooms.get(roomId);
    if (!room) return { status: 404 };
    if (!room.origins.has(origin)) return { status: 403 };
    const grant = verifyGrant(key, token, roomId, origin, now);
    if (!grant) return { status: 401 };
    for (const [nonce, expiresAt] of spent) {
      if (expiresAt <= now) spent.delete(nonce);
    }
    if (spent.has(grant.nonce)) return { status: 401 };

    const players = occupants.get(roomId);
    if (active >= MAX_SESSIONS || players.size >= room.maxPlayers || players.has(grant.player) ||
        spent.size >= MAX_SPENT_GRANTS) return { status: 429 };
    spent.set(grant.nonce, grant.expiresAt);
    players.add(grant.player);
    active++;
    let released = false;
    return {
      target: room.target,
      release() {
        if (released) return;
        released = true;
        players.delete(grant.player);
        active--;
      },
    };
  };
}

export function roomFromPath(path) {
  return /^\/rooms\/([A-Za-z0-9_-]{1,48})$/.exec(path)?.[1];
}

export function grantFromProtocols(header) {
  const prefix = `${PROTOCOL},`;
  if (typeof header !== 'string' || !header.startsWith(prefix)) return;
  const offered = header.slice(prefix.length).replace(/^[ \t]*/, '');
  if (offered.startsWith('grant.') && tokenPattern.test(offered.slice(6))) return offered.slice(6);
}

export class TokenBucket {
  constructor(unitsPerSecond, burst, clock = () => performance.now()) {
    this.rate = unitsPerSecond;
    this.burst = burst;
    this.clock = clock;
    this.available = burst;
    this.last = clock();
  }

  take(cost) {
    const now = this.clock();
    this.available = Math.min(this.burst, this.available + (now - this.last) * this.rate / 1000);
    this.last = now;
    if (cost > this.available) return false;
    this.available -= cost;
    return true;
  }
}
