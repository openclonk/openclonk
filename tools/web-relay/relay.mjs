import { once } from 'node:events';
import { STATUS_CODES } from 'node:http';
import { createServer } from 'node:https';
import { createConnection } from 'node:net';
import { WebSocket, WebSocketServer } from 'ws';
import { NativeFrameGuard } from './framing.mjs';
import { compileRooms, createAdmission, grantFromProtocols, PROTOCOL, roomFromPath, TokenBucket } from './policy.mjs';

const LOOPBACK = '127.0.0.1';
const MAX_MESSAGE = 256 * 1024;
const MAX_QUEUE = 512 * 1024;
const BYTES_PER_SECOND = 2 * 1024 * 1024;
const BYTE_BURST = 4 * 1024 * 1024;
const CONNECT_TIMEOUT_MS = 3000;
const IDLE_TIMEOUT_MS = 90000;
const CLOSE_TIMEOUT_MS = 1000;

function reject(socket, status) {
  socket.end(`HTTP/1.1 ${status} ${STATUS_CODES[status]}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
  // Bound shutdown even if the client leaves its write side open.
  socket.setTimeout(CLOSE_TIMEOUT_MS, () => socket.destroy());
}

function isWebSocketUpgrade(request, head) {
  const headers = request.headers;
  return request.method === 'GET' && request.httpVersion === '1.1' && head.length === 0 &&
    headers.upgrade?.toLowerCase() === 'websocket' &&
    headers.connection?.split(',').some(value => value.trim().toLowerCase() === 'upgrade') &&
    headers['sec-websocket-version'] === '13' && /^[A-Za-z0-9+/]{22}==$/.test(headers['sec-websocket-key']) &&
    headers['transfer-encoding'] === undefined &&
    (headers['content-length'] === undefined || headers['content-length'] === '0');
}

function relay(ws, tcp) {
  const fromBrowser = new NativeFrameGuard();
  const fromNative = new NativeFrameGuard();
  const browserBytes = new TokenBucket(BYTES_PER_SECOND, BYTE_BURST);
  const nativeBytes = new TokenBucket(BYTES_PER_SECOND, BYTE_BURST);
  const browserMessages = new TokenBucket(1024, 2048);
  const idle = setTimeout(() => finish(1008, 'idle timeout'), IDLE_TIMEOUT_MS);
  let stopped = false;
  let wsCloseTimer;

  function finish(code, reason, drainTcp = false) {
    if (stopped) return;
    stopped = true;
    clearTimeout(idle);
    if (drainTcp) {
      const deadline = setTimeout(() => tcp.destroy(), CLOSE_TIMEOUT_MS);
      tcp.once('close', () => clearTimeout(deadline));
      tcp.end(() => tcp.destroy());
    } else {
      tcp.destroy();
    }
    if (ws.readyState === WebSocket.OPEN) {
      ws.resume(); // Allow the close reply even while browser reads were paused.
      ws.close(code, reason);
    }
    if (ws.readyState !== WebSocket.CLOSED) {
      wsCloseTimer = setTimeout(() => ws.terminate(), CLOSE_TIMEOUT_MS);
    }
  }

  function allowBrowserMessage(size) {
    if (stopped) return false;
    if (browserMessages.take(1) && browserBytes.take(size)) return true;
    finish(1008, 'browser rate limit');
    return false;
  }

  ws.on('message', (data, isBinary) => {
    if (!allowBrowserMessage(data.length)) return;
    if (!isBinary) return finish(1003, 'binary stream required');
    if (data.length === 0) return finish(1008, 'empty stream chunk');
    let bytes;
    try {
      bytes = fromBrowser.push(data);
    } catch {
      return finish(1008, 'invalid native framing');
    }
    idle.refresh();
    if (!bytes.length) return;
    if (tcp.writableLength + bytes.length > MAX_QUEUE) return finish(1008, 'TCP queue limit');
    if (!tcp.write(bytes)) ws.pause();
  });
  tcp.on('drain', () => { if (!stopped) ws.resume(); });

  ws.on('ping', data => {
    if (!allowBrowserMessage(data.length)) return;
    if (ws.bufferedAmount + data.length + 10 > MAX_QUEUE) return finish(1008, 'WSS queue limit');
    if (ws.readyState === WebSocket.OPEN) ws.pong(data);
  });
  ws.on('pong', data => { allowBrowserMessage(data.length); });

  tcp.on('data', data => {
    if (stopped) return;
    if (!nativeBytes.take(data.length)) return finish(1008, 'native rate limit');
    let bytes;
    try {
      bytes = fromNative.push(data);
    } catch {
      return finish(1011, 'invalid native framing');
    }
    idle.refresh();
    if (!bytes.length) return;
    if (ws.readyState !== WebSocket.OPEN) return;
    if (ws.bufferedAmount + bytes.length + 10 > MAX_QUEUE) return finish(1008, 'WSS queue limit');
    tcp.pause();
    ws.send(bytes, { binary: true }, error => {
      if (stopped) return;
      if (error) finish(1011, 'WSS write failed');
      else tcp.resume();
    });
  });

  tcp.on('end', () => {
    if (fromNative.atBoundary) finish(1000, 'native connection closed');
    else finish(1011, 'truncated native frame');
  });
  tcp.on('error', () => finish(1011, 'native connection failed'));
  tcp.on('close', () => finish(1011, 'native connection lost'));
  ws.on('error', () => finish(1011, 'WSS connection failed'));
  ws.on('close', code => {
    clearTimeout(wsCloseTimer);
    const clean = code === 1000 || code === 1001 || code === 1005;
    finish(1000, '', clean && fromBrowser.atBoundary);
  });
}

export async function startRelay({ enabled, port, tls, rooms, grantKey }) {
  if (enabled !== true) throw new Error('relay is disabled');
  if (!Number.isInteger(port) || port < 0 || port > 65535) throw new Error('invalid relay port');
  if (!tls?.key || !tls.cert) throw new Error('a TLS key and certificate are required');
  if (!Buffer.isBuffer(grantKey) || grantKey.length !== 32) throw new Error('invalid grant key');

  const admit = createAdmission(compileRooms(rooms), grantKey);
  const upgrades = new TokenBucket(16, 32);
  const sockets = new Set();
  const nativeSockets = new Set();
  const wss = new WebSocketServer({
    noServer: true,
    clientTracking: false,
    perMessageDeflate: false,
    allowSynchronousEvents: false,
    autoPong: false,
    maxPayload: MAX_MESSAGE,
    maxFragments: 256,
    maxBufferedChunks: 1024,
    handleProtocols: () => PROTOCOL,
  });
  const server = createServer({
    key: tls.key,
    cert: tls.cert,
    minVersion: 'TLSv1.2',
    handshakeTimeout: 5000,
    headersTimeout: 5000,
    requestTimeout: 5000,
    connectionsCheckingInterval: 1000,
    maxHeaderSize: 8192,
  }, (_request, response) => {
    response.writeHead(404, { Connection: 'close' }).end();
  });
  server.maxConnections = 64;
  server.setTimeout(10000, socket => socket.destroy());
  server.on('connection', socket => {
    sockets.add(socket);
    socket.once('close', () => sockets.delete(socket));
  });

  server.on('upgrade', (request, socket, head) => {
    socket.on('error', () => socket.destroy());
    if (!upgrades.take(1)) return reject(socket, 429);
    if (!isWebSocketUpgrade(request, head)) return reject(socket, 400);
    const roomId = roomFromPath(request.url);
    if (!roomId) return reject(socket, 404);
    const grant = grantFromProtocols(request.headers['sec-websocket-protocol']);
    const reservation = admit(roomId, request.headers.origin, grant);
    if (reservation.status) return reject(socket, reservation.status);

    socket.pause();
    const tcp = createConnection({ ...reservation.target, family: 4, noDelay: true });
    nativeSockets.add(tcp);
    let upgraded = false;
    let pending = true;
    let openSides = 2;
    const release = () => { if (--openSides === 0) reservation.release(); };
    const deadline = setTimeout(() => fail(504), CONNECT_TIMEOUT_MS);

    function fail(status) {
      if (!pending) return;
      pending = false;
      clearTimeout(deadline);
      tcp.destroy();
      if (!socket.destroyed) reject(socket, status);
    }

    socket.once('close', () => {
      pending = false;
      clearTimeout(deadline);
      if (!upgraded) tcp.destroy();
      release();
    });
    tcp.once('close', () => {
      nativeSockets.delete(tcp);
      fail(502);
      release();
    });
    tcp.on('error', () => fail(502));
    tcp.once('connect', () => {
      if (!pending) return;
      pending = false;
      clearTimeout(deadline);
      socket.setTimeout(0);
      wss.handleUpgrade(request, socket, head, ws => {
        upgraded = true;
        relay(ws, tcp);
        socket.resume();
      });
    });
  });

  server.listen({ host: LOOPBACK, port });
  await once(server, 'listening');
  let closing;
  return {
    port: server.address().port,
    close() {
      if (!closing) {
        const nativeClosed = [...nativeSockets].map(tcp => new Promise(resolve => {
          tcp.once('close', resolve);
          tcp.destroy();
        }));
        const serverClosed = new Promise((resolve, rejectClose) => {
          server.close(error => error ? rejectClose(error) : resolve());
        });
        for (const socket of sockets) socket.destroy();
        const wssClosed = new Promise(resolve => wss.close(resolve));
        closing = Promise.all([serverClosed, wssClosed, ...nativeClosed]).then(() => {});
      }
      return closing;
    },
  };
}
