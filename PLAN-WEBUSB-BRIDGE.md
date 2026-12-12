# PLAN: USB micro:bit bridge in the browser (WebUSB)

Replace the cellular nRF93M1 gateway with **one micro:bit plugged into a teacher's
computer or Android phone**, relayed by a web page. Implements `docs/next-steps.md` §2,
but over **WebUSB (DAPLink serial via DAPjs)** instead of Web Serial so the same code runs on
desktop Chrome/Edge and Android Chrome (USB OTG). iOS/iPadOS is out of scope (no WebUSB, no
Web Serial in WebKit); the page says so.

One phase per session. Server is proven with a host-side test before any micro:bit or browser
work (same rule as the OSCORE platform).

## Architecture

```
student micro:bits ──radio 'J'──▶ bridge micro:bit ──USB serial (hex lines)──▶ browser page
        ▲                              │                                         │
        └──────────radio 'K'───────────┘◀──────── 'K' frames ◀── HTTPS POST /api/microbit/relay
```

- **Frames are end-to-end OSCORE** between each student micro:bit and the server. The bridge
  micro:bit and the page see only ciphertext, exactly like the cellular gateway, so a teacher
  login is enough to authorize relaying (no provisioned gateway identity).
- **Serial line protocol** (115200 8N1, `\n`-terminated ASCII, one frame per line):
  - bridge → host: `J <hex frame> <rssi>` for each received `'J'` packet; `I <version> <group>` on boot/ready.
  - host → bridge: `K <hex frame>` → `radio.sendRawPacket`; `G <0..255>` set radio group; `?` → `I ...`.
  - Hex rather than raw bytes: frames are ≤64 B, so ≤130 chars/line, trivially fast, and robust
    against DAPLink serial framing. Unknown lines are ignored.
- **HTTPS relay endpoint** (core, generic): `POST /api/microbit/relay`, auth required, JSON
  `{"frames":[{"f":"<base64>","r":-60,"a":120}]}` (≤16) →
  `{"responses":[{"s":<serial>,"f":"<base64>"}]}`. Shares `relayRadioFrame` with CoAP `POST /g`
  (same decrypt, per-class rate limits, ingest, shadow delta). Decryption happens only on the
  server; the bridge micro:bit and the page never hold keys.
- **Class-agnostic**, like the cellular gateway: a bridge relays every `'J'` frame it hears on its
  group/band, from any class or school. The server routes by child serial + class key.

## Phase 1 — Server: HTTPS relay endpoint (core repo + bitrelay hook)

**Status 2026-12-12: DONE. Core d98bd94 → v0.1.0-preview.19, deployed to bitrelay.fly.dev; gate passed (anon 401, superuser 200 `{"responses":[]}`). Empty batch is 400 by design.**
Core: `deviceapi.RelayBatch` + `RelaySource` (shared by `/g`), `relay_http.go`
(`POST /api/microbit/relay`, JSON base64), `MICROBIT_RELAY_RULE` env filter on the auth record
(superusers bypass), `MICROBIT_BRIDGE_BATCHES_PER_MIN` (default 120/user), migration
`1718000035_microbit_last_bridge`, unit tests `deviceapi/relay_http_test.go`, live E2E step 9 in
`microbitclassapi/bitrelay_e2e_test.go`. Bitrelay: rule set in `deploy/Dockerfile` +
`docker-compose.yml`, `config.bridge: true`, UI shows "USB bridge (you)". Superuser-relayed
frames clear both `last_gateway` and `last_bridge`.

1. In `go/internal/platform/deviceapi`, factor `relayRadioFrame` + the batch loop out of
   `handleGateway` into a transport-agnostic `RelayBatch(frames, gatewayRef) []GatewayResponse`.
   CoAP `/g` keeps its behaviour byte-for-byte.
2. Register `POST /api/microbit/relay` (PocketBase router, `RequireAuth`). Per-user batch rate limit
   (reuse `GatewayLimits.AllowGatewayBatch` keyed `user:<id>`). New core migration: `devices.last_bridge`
   (relation → `users`, max 1). A bridged frame sets `last_bridge` = relaying user and clears
   `last_gateway`; a `/g` frame sets `last_gateway` and clears `last_bridge`. Teacher UI shows
   "USB bridge (<teacher name>)" vs the gateway name.
3. Authorization hook for the add-on: a hookable predicate on the *relaying user* (not per child).
   Core default = any authed user; bitrelay requires the user to be a member of some school.
   Frames are E2E-protected, so the only risk is quota use, bounded by the per-user batch limit
   and the existing per-class limits applied after decryption.
4. Tests: extend `microbitclassapi/bitrelay_e2e_test.go` — simulated student micro:bit
   (`mustMicrobitClient`) → HTTPS relay → telemetry row + valid `'K'` that the simulated client
   accepts; reject unauthenticated; >16 frames → 400; rate limit → 429; `last_bridge` /
   `last_gateway` switch correctly between the two paths. **Duplicate relay:** the same `'J'`
   frame via two bridges (and via bridge + CoAP `/g`) → exactly one telemetry row, one `'K'`,
   the second copy fails the OSCORE replay check before the per-class quota is charged.
   CoAP `/g` tests unchanged.
5. bitrelay `server/pb_hooks`: "member of any school" check for relay; `GET /api/bitrelay/config` advertises
   `bridge: true`.
6. Release `v0.1.0-preview.19`, `IOTCORE_TAG=0.1.0-preview.19 ./deploy.sh` in `bitrelay-fly`.

**Gate:** Go tests green; `curl` with a teacher token against bitrelay.fly.dev returns
`{"responses":[]}` for an empty batch and 401 without a token.

## Phase 2 — Bridge micro:bit + host script

**Status 2026-12-12: DONE. Gate passed on bitrelay.fly.dev: student V2 (example, real class code) →
bridge V2 → `test/bridge-host.py` with a teacher token: every 20 s `temp` uplink got a 17 B `'K'` in
95–200 ms, telemetry rows stored, `devices.last_bridge` = teacher, `last_gateway` empty; shadow
`msg="hi"`, `led=1` came down in a 39 B `'K'`, student acked at once (reported = desired, v2).**
Earlier: raw loopback on two V2s.
`bridge.ts` (`bitrelay.bridge()`, group "Bridge") + C++ shims `_bridgeRead/_bridgeRssi/_bridgeSend`
in `bitrelay.cpp`: `radio.readRawPacket` zero-pads to the max packet size and drops the length, but
the server needs the exact `'J'` length (no length field in the ciphertext), so the bridge reads CODAL
`datagram.recv()` directly. CODAL caps a datagram at 61 B (= `JC_FRAME_MAX` = server `MaxFrame`); a
longer `K` was silently truncated, so the bridge now drops `K` > 61 B. Loopback: 7–62 B `J` frames
exact incl. trailing zeros, `K` down, `G`/`?`/junk lines OK. `makecode/bridge/` → V2-only
`server/pb_public/bitrelay-bridge.hex` (mbcodal; not yet deployed). `test/bridge-host.py` (pyserial +
stdlib HTTP): 401 path checked against bitrelay.fly.dev. macOS flashing tip: `cat x.hex >
/Volumes/MICROBIT/x.hex; sync` (plain `cp` hit DAPLink "transfer timed out").

1. **micro:bit V2 only** (V1 deliberately skipped to keep one extension and one hex). New block
   `bitrelay bridge || group $group` in the existing `makecode/libs/bitrelay` extension that
   implements the line protocol with `radio.readRawPacket`, `radio.receivedPacket(SignalStrength)`,
   `serial.redirectToUSB`, `serial.setBaudRate(115200)`, `serial.onDataReceived(NewLine)`.
   Shows an icon on ready / blinks on traffic. Uses the extension's existing
   `MICROBIT_RADIO_MAX_PACKET_SIZE=64` config; the bridge never calls the OSCORE C++.
2. `makecode/bridge/` example project; build a prebuilt `bitrelay-bridge.hex`
   (V2) and serve it from `pb_public/`.
3. `test/bridge-host.py` (pyserial + requests): reads `J` lines, POSTs `/api/microbit/relay`
   with a teacher token, writes `K` lines back. Desktop stand-in for the web page.

**Gate:** a real student micro:bit running `bitrelay start class …` + `send value` gets its
`'K'` ack (connected state) through bridge micro:bit + host script → telemetry visible in the
teacher UI on bitrelay.fly.dev; shadow command (`set …`) reaches the student.

## Phase 3 — Web page bridge (desktop Chrome)

**Status 2026-12-12: built; macOS Chrome verified against bitrelay.fly.dev (page served from
localhost:8765); deployed to bitrelay.fly.dev 2026-12-12 (bitrelay working tree, iotcore preview.19). Windows/ChromeOS check pending.** Served with no Cache-Control, so a stale `bridge.js` is possible after updates.
`server/pb_public/bridge.js` (`BitrelayBridge.mount`), card `#bridgeCard` in `index.html` shown when
`/api/bitrelay/config` says `bridge: true`; vendored `vendor/dap.umd.js` (DAPjs 2.3.0, MIT). One I/O
loop owns the DAPLink (serial read every 15 ms when idle, writes chunked to 62 chars: DAPjs `serialWrite`
does not split and the WebUSB transport truncates to 64 B). Batching: send as soon as idle, frames
arriving during the one in-flight request form the next batch (≤16); queue ≤64, frames >5 min dropped;
429/5xx/network → requeue + back-off 1→30 s; 400/401/403 → drop + hint. Class view refreshes ≤ every 15 s.
Verified: first frame 98 ms RTT, shadow `msg="web"` delivered + acked (v3), `G 5`/`G 0` round trip,
"Flash bridge program" over WebUSB in 16 s then auto-resume, synthetic 503 outage back-off
1/2/4/8/16/30 s then queued frames delivered, page reload resumes without the chooser (getDevices),
tab-hidden warning, beforeunload guard. Unplug → "unplugged" at once; replug → auto-reopen in ~9 s. Bug found on
replug: the `G`/`?` sent on open were lost while the micro:bit booted (answer took ~7 s), so the bridge
could stay on the wrong group; now `?` is retried every 2.5 s (≤8×) and every `I` reconciles the group
with a `G` (verified: chosen group 2, bridge booted on 0, page moved it back to 2). Browser cache can
serve a stale `bridge.js` after an update (seen with the test server): consider a `?v=` on the tag. Chrome throttles timers in background tabs (≥1 s, and
intensive throttling after 5 min), hence the "keep this tab in front" warning; revisit in Phase 4.

1. Teacher UI: "USB bridge" panel in `server/pb_public/index.html` (own module `bridge.js`).
   Vendored DAPjs (no CDN), `navigator.usb.requestDevice({filters:[{vendorId:0x0d28}]})`,
   DAPLink serial at 115200, line splitter, the protocol above.
2. Batching: flush on first frame, collect up to 16 frames or 100 ms, one request in flight;
   `K` responses written back immediately. Counters (frames up/down, last RTT, errors), log tail.
3. Robustness: auto-reconnect on `usb disconnect`/`connect` (`navigator.usb.getDevices()`),
   token refresh, back-off on 429/5xx, Wake Lock while bridging, warn on tab hide.
4. "Flash bridge program" button: DAPjs flashes `bitrelay-bridge.hex` (fallback: download link
   for drag-and-drop to MICROBIT drive). Radio group selector → `G` command.
5. Feature detection: no `navigator.usb` → explain (iOS/Firefox/Safari unsupported, use Chrome/Edge
   on a computer or Android).

**Gate:** Phase 2 test passes with the page instead of the script, on macOS + one Windows or
ChromeOS machine (Windows needs no driver: DAPLink has WinUSB descriptors — verify).

## Phase 4 — Android + docs

1. Android Chrome with USB-OTG: permission flow, reconnect after screen-off, Wake Lock,
   layout on a phone screen.
2. `docs/teacher.md` / `docs/self-hosting.md`: bridge setup, browser support table, the
   "V2 only" and "keep this tab open" caveats; update `docs/next-steps.md` §2 → done; README.

**Gate:** 30-minute classroom-style run on an Android phone with ≥3 student micro:bits, no lost
acks beyond radio loss; teacher UI shows all three.

## To verify on hardware (no decision needed)

- Windows: WebUSB to DAPLink without a driver (WinUSB descriptors).
- Minimum V2 DAPLink version with WebUSB serial.
- Android: reconnect after screen-off / OTG replug.
