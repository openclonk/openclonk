# Engine handoff for the parent task

The C++ transport is built by the explicit `web-transport-smoke` target. It has passed framed exchanges against a mock TCP peer in Chrome, Firefox and WebKit. The following steps describe the remaining OpenClonk game and resource integration.

## Web join path

1. **Configuration.** Proposed build flag `OC_WEB_PRIVATE_ROOMS=OFF` by default, valid only with `OC_PLATFORM_WEB`. Add one Web-only runtime argument `--web-room=<room-id>` in `C4Application::ParseCommandLine`. With no flag, retain the existing startup path. When present, require a matching in-memory descriptor already populated by the HTTPS bootstrap. Reject simultaneous `--join`, `--host`, or `--nonetwork` in this mode. Use a join-only central-control lobby and fail closed on missing or mismatched metadata. The descriptor carries `roomId`, `relayUrl`, `grant`, `engineRevision`, `resourceHashes` (SHA-256 by logical resource ID or path), and trusted `C4Network2Reference` data for the host core, game state and resources. Keep the grant out of `argv` and persisted config since `ParseCommandLine` logs the argument vector. A retry needs a fresh grant.
2. **TCP transport slot.** In `C4Network2IO::Init`, install an Emscripten-only `C4NetIO` implementation in the existing `C4NetIO *pNetIO_TCP` slot. `getNetIO(P_TCP)`, `MsgIO()` and `DataIO()` will resolve to the same transport with UDP absent. `C4Network2Client::SetMsgConn` and `SetDataConn` already let one connection serve both roles. Skip discovery, reference server, UPnP and UDP initialization for this path. Inline browser event handlers should enqueue owned open, binary data and terminal events keyed by generation. Pump the queue without blocking from the cooperative browser tick, in the scheduler position corresponding to IO before interactive-event dispatch. `C4InteractiveThread::AddProc` starts a scheduler thread in native builds. Pair adapter teardown in `C4Network2IO::Clear` with whichever browser tick registration is chosen, invalidate the generation, and suppress stale callbacks. Implement the `C4NetIO` send, close and statistics surface for the single peer and keep native broadcast operations unavailable.
3. **Connection identity and codec.** In the Web path of `C4Network2::InitClient`, retain the revision, host core and game metadata from the reference, and hand exactly one synthetic `P_TCP` candidate to `C4Network2IO::Connect`. Allocate a non-null local alias scoped to the active room and attempt. Use it consistently for `OnConn(peer, connect, nullptr, io)`, `C4NetIOPacket` source addresses and `OnDisconn`. Dispatch `OnConn` only after WSS `open` because the relay waits for native TCP connect. Honor the callback's bool and emit exactly one terminal callback even for pre-open failure. Leave packet revisions, connection IDs, packet dispatch and native handshakes with the existing `C4Network2IO` and `C4Network2IOConnection` paths. Extract a transport-neutral helper from `C4NetIOTCP::PackPacket` and `UnpackPacket` and use it in the adapter. The inspected implementation writes and reads a host-order `uint32_t` after `0xff` (five header bytes), so the relay's supported target is little-endian. Use explicit unaligned-safe little-endian reads/writes for the Web path and preserve native behavior on other byte orders. Buffer split headers and payloads, parse coalesced frames and deliver complete packets in order. Apply the relay's frame and chunk limits, use bounded queues and monitor the browser WebSocket's `bufferedAmount` before flushing sends.
4. **Route enforcement.** Bypass reference address enumeration and `InitialConnect::TryNext` in the Web path. In `C4Network2IO::ConnectWithSocket`, reject alternate addresses, other protocols and supplied native sockets when the room transport is active. Skip `InitPuncher` and local address announcements from `C4Network2::InitNetIO`. Gate peer dialing in `C4Network2Client::DoConnectAttempt` and `DoTCPSimultaneousOpen`, including attempts triggered by `PID_Addr` and `PID_TCPSimOpen`. The latter can reach a `dynamic_cast<C4NetIOTCP*>` and `Bind`. Keep existing join, packet and resource semantics on the selected host connection. Audit reliance on UDP broadcast, native notifications and connection timers with both roles on TCP.
5. **Continuations.** Resume the join branch in `C4Game::Init` through its trusted reference path and `InitNetworkFromReference`. Split the blocking work at `C4Network2::InitClient`, `DoLobby` and `RetrieveRes` into state that progresses on ordinary ticks, retaining cancellation, deadlines and cleanup. Carry the resource continuation through `RetrieveScenario` and subsequent `Parameters.GameRes.RetrieveFiles()`. Verify completed groups against the descriptor's whole-file hashes before promotion, and stage joins and merged scenario files in scratch. Keep the native paths on their existing startup flow.

## Native fixture configuration for later interop work

Use a matching `openclonk-server` build and resources in an isolated network environment. `C4NetIOTCP::Listen` binds `addr_t::Any` and there is no TCP bind-address override in the inspected CLI. For later loopback-only native testing, isolate the native listener with a network namespace, VM or an equivalent host firewall boundary before running it. The relay tests in this package use a mock loopback listener.

Use an isolated engine config with the following `[Network]` values. `ControlMode=1` selects `CNM_Central`.

```ini
[Network]
ControlMode=1
PortDiscovery=-1
PortRefServer=-1
EnableUPnP=0
PuncherAddress=
MasterServerSignUp=0
LeagueServerSignUp=0
```

```sh
openclonk-server --config=/path/to/room.cfg --network --lobby --tcpport=11112 --udpport=-1 --nosignup --noleague --noruntimejoin /path/to/scenario.ocs
```

Use `--config=...` with `=` since the early config load looks for that literal prefix. `--network --lobby` enables host startup without the port resets performed by `--host`. Configure one native server and one target per room. Feed trusted reference data to the browser separately for this fixture. Leave running-game joins for a later gate. Compare fixed-tick control, terrain, object and RNG fingerprints between matching native and Wasm replays before enabling mixed-client play. Then verify lobby, initial resources, ready/start, controls, chat, disconnect and reconnect with fresh grants.
