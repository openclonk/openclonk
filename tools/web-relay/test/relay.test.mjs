import assert from 'node:assert/strict';
import { once } from 'node:events';
import { readFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { test } from 'node:test';
import { WebSocket } from 'ws';
import { GRANT_TTL, issueGrant, PROTOCOL } from '../policy.mjs';
import { startRelay } from '../relay.mjs';

const LOOPBACK = '127.0.0.1';
const ORIGIN = 'https://play.example.test';
const key = Buffer.alloc(32, 0x5a);
const tls = {
  cert: readFileSync(new URL('fixtures/loopback-cert.pem', import.meta.url)),
  key: readFileSync(new URL('fixtures/loopback-test-key.pem', import.meta.url)),
};
const options = { timeout: 5000 };

async function harness(t) {
  let gateway;
  const clients = new Set();
  const peers = new Set();
  const servers = [];
  t.after(async () => {
    for (const client of clients) client.terminate();
    await gateway?.close();
    for (const peer of peers) peer.destroy();
    await Promise.all(servers.map(server => new Promise(resolve => server.close(resolve))));
  });

  async function backend() {
    const server = createServer(socket => {
      peers.add(socket);
      socket.on('error', () => socket.destroy());
      socket.once('close', () => peers.delete(socket));
    });
    server.listen({ host: LOOPBACK, port: 0 });
    await once(server, 'listening');
    servers.push(server);
    return server;
  }

  const alpha = await backend();
  const beta = await backend();
  const room = server => ({ target: { host: LOOPBACK, port: server.address().port }, origins: [ORIGIN], maxPlayers: 2 });
  gateway = await startRelay({
    enabled: true, port: 0, tls, grantKey: key, rooms: { alpha: room(alpha), beta: room(beta) },
  });

  function request(roomId, token, origin = ORIGIN, path = `/rooms/${roomId}`) {
    const protocols = token ? [PROTOCOL, `grant.${token}`] : [PROTOCOL];
    const ws = new WebSocket(`wss://${LOOPBACK}:${gateway.port}${path}`, protocols, {
      origin, ca: tls.cert, handshakeTimeout: 4000, perMessageDeflate: false,
    });
    clients.add(ws);
    ws.on('error', () => {});
    ws.once('close', () => clients.delete(ws));
    return ws;
  }

  return { alpha, beta, request, gateway };
}

function grant(roomId, playerId = 'player', now) {
  return issueGrant(key, { roomId, origin: ORIGIN, playerId }, now);
}

function refusal(ws) {
  return new Promise((resolve, reject) => {
    ws.once('open', () => reject(new Error('unexpected upgrade')));
    ws.once('error', reject);
    ws.once('unexpected-response', (request, response) => {
      response.resume();
      request.destroy();
      resolve(response.statusCode);
    });
  });
}

function collect(stream, eventName) {
  const chunks = [];
  let written = 0;
  const waiters = [];
  stream.on(eventName, (chunk, isBinary) => {
    if (eventName === 'message') assert.equal(isBinary, true);
    chunks.push(chunk);
    written += chunk.length;
    for (let i = waiters.length - 1; i >= 0; i--) {
      if (written >= waiters[i].size) {
        const [waiter] = waiters.splice(i, 1);
        waiter.resolve(Buffer.concat(chunks));
      }
    }
  });
  return {
    bytes: () => Buffer.concat(chunks),
    until(size) {
      if (written >= size) return Promise.resolve(Buffer.concat(chunks));
      return new Promise(resolve => waiters.push({ size, resolve }));
    },
  };
}

async function open({ request }, roomId, server, token = grant(roomId)) {
  const connected = once(server, 'connection');
  const ws = request(roomId, token);
  const fromNative = collect(ws, 'message');
  const [[tcp]] = await Promise.all([connected, once(ws, 'open')]);
  assert.equal(ws.protocol, PROTOCOL);
  return { ws, tcp, fromNative, fromBrowser: collect(tcp, 'data') };
}

const one = Buffer.from('ff0300000001ff03', 'hex');
const two = Buffer.from('ff040000000407090b', 'hex');

test('WSS rejects unsigned, expired, wrong-room, wrong-origin and replayed requests before dialing', options, async t => {
  const fixture = await harness(t);
  const { alpha, beta, request } = fixture;
  let alphaDials = 0;
  let betaDials = 0;
  alpha.on('connection', () => alphaDials++);
  beta.on('connection', () => betaDials++);
  const first = grant('alpha');

  assert.equal(await refusal(request('alpha')), 401);
  assert.equal(await refusal(request('alpha', first, 'https://unlisted.example.test')), 403);
  assert.equal(await refusal(request('alpha', first, ORIGIN, '/rooms/alpha?target=127.0.0.1')), 404);
  assert.equal(await refusal(request('beta', first)), 401);
  assert.equal(await refusal(request('alpha', grant('alpha', 'expired', Math.floor(Date.now() / 1000) - GRANT_TTL))), 401);
  const { ws } = await open(fixture, 'alpha', alpha, first);
  assert.equal(await refusal(request('alpha', first)), 401);
  assert.equal(await refusal(request('alpha', grant('alpha'))), 429);
  await open(fixture, 'beta', beta);
  assert.equal(alphaDials, 1);
  assert.equal(betaDials, 1);
  const closed = once(ws, 'close');
  ws.close(1000);
  assert.equal((await closed)[0], 1000);
  assert.equal(await refusal(request('alpha', first)), 401);
});

test('paired room sockets preserve framing, stream order and isolation in both directions', options, async t => {
  const fixture = await harness(t);
  const alpha = await open(fixture, 'alpha', fixture.alpha);
  const beta = await open(fixture, 'beta', fixture.beta);

  // A native header spans two WSS messages. The second message has WS fragments and coalesced native frames.
  alpha.ws.send(one.subarray(0, 2));
  alpha.ws.send(one.subarray(2, 6), { fin: false });
  alpha.ws.send(Buffer.concat([one.subarray(6), two]));
  beta.ws.send(two);
  assert.deepEqual(await alpha.fromBrowser.until(one.length + two.length), Buffer.concat([one, two]));
  assert.deepEqual(await beta.fromBrowser.until(two.length), two);

  // Wait for forwarded bytes before sending more to guarantee a native-side split.
  alpha.tcp.write(Buffer.concat([two, one.subarray(0, 2)]));
  assert.deepEqual(await alpha.fromNative.until(two.length), two);
  alpha.tcp.write(one.subarray(2, 6));
  assert.deepEqual(await alpha.fromNative.until(two.length + 6), Buffer.concat([two, one.subarray(0, 6)]));
  const alphaClosed = once(alpha.ws, 'close');
  alpha.tcp.end(one.subarray(6));
  beta.tcp.write(one);
  assert.deepEqual(await alpha.fromNative.until(two.length + one.length), Buffer.concat([two, one]));
  assert.deepEqual(await beta.fromNative.until(one.length), one);
  assert.equal((await alphaClosed)[0], 1000);
});

test('TCP refusal fails the HTTP upgrade and spends the grant', options, async t => {
  const { alpha, request } = await harness(t);
  await new Promise((resolve, reject) => alpha.close(error => error ? reject(error) : resolve()));
  const token = grant('alpha');
  assert.equal(await refusal(request('alpha', token)), 502);
  assert.equal(await refusal(request('alpha', token)), 401);
});

test('a native frame bigger than one WSS message streams both ways with graceful browser close', options, async t => {
  const fixture = await harness(t);
  const { ws, tcp, fromBrowser, fromNative } = await open(fixture, 'alpha', fixture.alpha);
  const header = Buffer.from('ff00000600', 'hex'); // 384 KiB in little endian.
  const frame = Buffer.concat([header, Buffer.alloc(384 * 1024, 0xf3)]);
  for (let offset = 0; offset < frame.length; offset += 128 * 1024) {
    ws.send(frame.subarray(offset, offset + 128 * 1024));
  }
  assert.deepEqual(await fromBrowser.until(frame.length), frame);
  tcp.write(frame);
  assert.deepEqual(await fromNative.until(frame.length), frame);

  const nativeClosed = once(tcp, 'close');
  const wsClosed = once(ws, 'close');
  ws.send(two);
  ws.close(1000);
  assert.equal((await wsClosed)[0], 1000);
  await nativeClosed;
  assert.deepEqual(fromBrowser.bytes(), Buffer.concat([frame, two]));
});

test('text, malformed native framing and oversized WSS messages close without leaking to TCP', options, async t => {
  const fixture = await harness(t);
  const cases = [
    ['not binary', 1003],
    [Buffer.from('00', 'hex'), 1008],
    [Buffer.from('ff00000001', 'hex'), 1008],
    [Buffer.alloc(256 * 1024 + 1), 1009],
  ];
  for (const [index, [data, code]] of cases.entries()) {
    const { ws, tcp, fromBrowser } = await open(fixture, 'alpha', fixture.alpha, grant('alpha', `bad-${index}`));
    const tcpClosed = once(tcp, 'close');
    const wsClosed = once(ws, 'close');
    ws.send(data);
    assert.equal((await wsClosed)[0], code);
    await tcpClosed;
    assert.equal(fromBrowser.bytes().length, 0);
  }
});

test('native framing failures close WSS and never forward an invalid or incomplete header', options, async t => {
  const fixture = await harness(t);
  for (const [index, data] of [Buffer.from('ff02', 'hex'), Buffer.from('ff00000001', 'hex')].entries()) {
    const { ws, tcp, fromNative } = await open(fixture, 'beta', fixture.beta, grant('beta', `bad-${index}`));
    const wsClosed = once(ws, 'close');
    tcp.end(data);
    assert.equal((await wsClosed)[0], 1011);
    assert.equal(fromNative.bytes().length, 0);
  }
});

test('shutdown disconnects both sides and can be called again', options, async t => {
  const fixture = await harness(t);
  const { ws, tcp } = await open(fixture, 'alpha', fixture.alpha);
  const wsClosed = once(ws, 'close');
  const tcpClosed = once(tcp, 'close');
  await Promise.all([fixture.gateway.close(), fixture.gateway.close(), wsClosed, tcpClosed]);
});
