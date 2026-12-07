# OpenClonk private room relay

This optional standalone Node.js 22+ tool pairs each admitted WSS connection with a configured private native TCP target. Its listener is fixed to `127.0.0.1`, and startup requires both `--enable` and `"enabled": true` in a local config. The tool is independent of `tools/web`.

## Local commands

Run these from this directory. The tests use ephemeral loopback ports, a mock native peer and a test-only TLS key and certificate. `npm start` prints the disabled status and exits.

```sh
npm ci --ignore-scripts
npm test
npm start
```

For an explicit local relay run, copy `relay.example.json` to `relay.local.json` and set `enabled` to `true`. Supply a TLS certificate with an IP SAN for `127.0.0.1` that the local client trusts and its matching private key. Paths to these files and to the grant key resolve relative to the config. The grant key file holds a base64url-encoded 32-byte secret. Generate a new key once with `node -p "require('node:crypto').randomBytes(32).toString('base64url')"` and store it in the configured local key file. Port `0` requests an ephemeral listener port. Keep the local key, config and issued grants private.

```sh
npm start -- --enable --config relay.local.json
node cli.mjs issue --config relay.local.json --room test-room --player player-1 --origin https://127.0.0.1:5173
```

`issue` is for a trusted local operator or a local fixture. Issuing a grant ties it to the authenticated player ID supplied by the issuer, one room, one exact HTTPS origin and a 60-second validity window. A successful admission spends it before the TCP dial, including when the target refuses the connection. Replay tracking lasts for the life of the relay process. Rotate the signing key on restart when outstanding grants need to be invalidated immediately.

## Browser wire contract

Trusted room metadata supplies the room ID, WSS URL, short-lived grant, engine revision, resource hashes and native reference metadata. The relay's local config maps room IDs to numeric IPv4 targets in loopback or RFC 1918 ranges. Each room needs a dedicated target, an exact HTTPS origin allowlist and a player cap. The browser receives the route through the trusted descriptor. The relay consults its own config when dialing.

```js
const socket = new WebSocket(descriptor.relayUrl, ['oc-tcp-v1', `grant.${descriptor.grant}`]);
socket.binaryType = 'arraybuffer';
```

`relayUrl` uses `wss://127.0.0.1:<port>/rooms/<room-id>`. The server returns only `oc-tcp-v1` as the negotiated subprotocol. Keep the grant in memory and redact it from any handshake traces. A WSS `open` means the TCP socket connected. Subsequent messages carry nonempty binary chunks of the native byte stream. Read a little-endian `uint32` payload length after each `0xff` marker. The length includes the packet status byte. A frame may span messages, and messages can contain multiple frames. The relay validates frame boundaries and streams the original bytes in order. The transfer of a valid header can precede the rest of its payload.

The relay bounds capacity at 32 sessions per process, including pending TCP dials, with one session per player ID per room. It caps transport traffic at 2 MiB/s per direction with a 4 MiB burst and caps browser messages and control pings/pongs at 1,024/s with a 2,048-message burst. Limits include 256 KiB per incoming WSS message, 256 WSS fragments per message, 1 MiB per native payload and a 512 KiB user-space write budget per direction, apart from bounded WebSocket parsing and transport buffers. It applies backpressure with TCP `drain` and WSS send completion. TCP dial timeout is 3 seconds, and sessions close after 90 seconds without stream bytes. The HTTPS endpoint accepts only the room upgrade and uses TLS 1.2 or later.

Loopback tests establish byte relay and policy behavior with mock TCP endpoints. The browser smoke can run against the JavaScript WebSocket API or the separately built C++ adapter. The game launcher does not expose rooms. See [the engine handoff](ENGINE_HANDOFF.md) for the remaining gameplay and replay integration.

## Browser smoke

Install Playwright and its test browsers separately, then run the script from this directory. Use `chrome`, `firefox`, or `webkit` as the argument. Set `OC_PLAYWRIGHT_PACKAGE` if the local Playwright package is outside this project.

```powershell
node browser-smoke.mjs chrome
cmake --build ../../out/wasm --target web-transport-smoke
$env:OC_TEST_WASM_TRANSPORT = (Resolve-Path ../../out/wasm/web-transport-test).Path
node browser-smoke.mjs chrome
```

Both modes use an ephemeral HTTPS origin, the local WSS relay and a mock TCP peer. The Wasm mode checks the adapter's connect, receive and disconnect callbacks against the framed exchange.
