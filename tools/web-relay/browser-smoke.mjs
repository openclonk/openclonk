import assert from 'node:assert/strict';
import { randomBytes } from 'node:crypto';
import { once } from 'node:events';
import { readFile } from 'node:fs/promises';
import { createServer as createPageServer } from 'node:https';
import { createRequire } from 'node:module';
import { createServer as createPeerServer } from 'node:net';
import { join, resolve } from 'node:path';
import { issueGrant, PROTOCOL } from './policy.mjs';
import { startRelay } from './relay.mjs';

const name = process.argv[2] ?? 'chrome';
assert.ok(['chrome', 'firefox', 'webkit'].includes(name));
const require = createRequire(import.meta.url);
const playwright = require(process.env.OC_PLAYWRIGHT_PACKAGE
  ? resolve(process.env.OC_PLAYWRIGHT_PACKAGE) : 'playwright');
const host = '127.0.0.1';
const tls = {
  cert: await readFile(new URL('test/fixtures/loopback-cert.pem', import.meta.url)),
  key: await readFile(new URL('test/fixtures/loopback-test-key.pem', import.meta.url)),
};
const grantKey = randomBytes(32);
const roomId = 'browser-test';
const adapterDirectory = process.env.OC_TEST_WASM_TRANSPORT;
const adapterFiles = new Map();
if (adapterDirectory) {
  for (const file of ['transport.mjs', 'transport.wasm']) {
    adapterFiles.set('/' + file, await readFile(join(adapterDirectory, file)));
  }
}
const outgoing = [255, 3, 0, 0, 0, 17, 24, 31];
const incoming = [255, 4, 0, 0, 0, 4, 7, 9, 11];
const sockets = new Set();
const received = [];
const nativePeer = createPeerServer(socket => {
  sockets.add(socket);
  socket.on('error', () => socket.destroy());
  socket.on('close', () => sockets.delete(socket));
  socket.on('data', bytes => {
    received.push(...bytes);
    if (received.length === outgoing.length) {
      socket.write(Uint8Array.from(incoming.slice(0, 3)));
      socket.write(Uint8Array.from(incoming.slice(3)));
    }
  });
});
const pageServer = createPageServer(tls, (request, response) => {
  const contents = adapterFiles.get(request.url);
  if (contents) {
    response.writeHead(200, {
      'Content-Type': request.url.endsWith('.wasm') ? 'application/wasm' : 'text/javascript',
    });
    response.end(contents);
    return;
  }
  response.writeHead(200, { 'Content-Type': 'text/html' });
  response.end('<!doctype html><title>OpenClonk relay test</title>');
});
let relay;
let browser;
try {
  await Promise.all([nativePeer, pageServer].map(server => {
    server.listen(0, host);
    return once(server, 'listening');
  }));
  const origin = `https://${host}:${pageServer.address().port}`;
  relay = await startRelay({
    enabled: true, port: 0, tls, grantKey,
    rooms: { [roomId]: { target: { host, port: nativePeer.address().port }, origins: [origin], maxPlayers: 1 } },
  });
  const engine = name === 'chrome' ? playwright.chromium : playwright[name];
  browser = await engine.launch(name === 'chrome'
    ? { channel: 'chrome', args: ['--ignore-certificate-errors'] } : {});
  const page = await browser.newPage({ ignoreHTTPSErrors: true });
  await page.goto(origin);
  const grant = issueGrant(grantKey, { roomId, origin, playerId: 'browser-player' });
  if (adapterDirectory) {
    const state = await page.evaluate(async ({ port, grant }) => {
      const { default: instantiate } = await import('/transport.mjs');
      const wasm = await instantiate();
      const start = wasm.ccall('StartBrowserTransport', 'number', ['number', 'string'], [port, grant]);
      if (start !== 1) return start;
      const deadline = performance.now() + 8000;
      while (performance.now() < deadline) {
        const state = wasm._PumpBrowserTransport();
        if (state < 0 || state === 4) return state;
        await new Promise(resolve => setTimeout(resolve, 10));
      }
      return -5;
    }, { port: relay.port, grant });
    assert.equal(state, 4, 'Wasm adapter should connect, exchange a frame and disconnect');
  } else {
    const result = await page.evaluate(({ url, protocols, outgoing, size }) =>
      new Promise((resolve, reject) => {
        const ws = new WebSocket(url, protocols);
        ws.binaryType = 'arraybuffer';
        const bytes = [];
        const timeout = setTimeout(() => {
          ws.close();
          reject(new Error('WSS exchange timed out'));
        }, 8000);
        ws.onopen = () => {
          ws.send(Uint8Array.from(outgoing.slice(0, 2)));
          ws.send(Uint8Array.from(outgoing.slice(2)));
        };
        ws.onmessage = event => {
          bytes.push(...new Uint8Array(event.data));
          if (bytes.length < size) return;
          clearTimeout(timeout);
          const protocol = ws.protocol;
          ws.close();
          resolve({ protocol, bytes });
        };
        ws.onerror = () => {
          clearTimeout(timeout);
          reject(new Error('Browser WSS connection failed'));
        };
      }), {
      url: `wss://${host}:${relay.port}/rooms/${roomId}`,
      protocols: [PROTOCOL, `grant.${grant}`], outgoing, size: incoming.length,
    });
    assert.deepEqual(result, { protocol: PROTOCOL, bytes: incoming });
  }
  assert.deepEqual(received, outgoing);
  const client = adapterDirectory ? 'Wasm adapter' : 'browser WebSocket';
  console.log(`${name} ${browser.version()}: ${client}, HTTPS origin, WSS upgrade and bidirectional framed TCP bytes passed`);
} finally {
  await browser?.close();
  await relay?.close();
  for (const socket of sockets) socket.destroy();
  await Promise.all([nativePeer, pageServer].filter(server => server.listening)
    .map(server => new Promise(resolve => server.close(resolve))));
}
