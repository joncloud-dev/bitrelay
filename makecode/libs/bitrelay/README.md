# Bitrelay MakeCode extension (micro:bit V2)

End-to-end OSCORE uplink for BBC micro:bit V2 classrooms through a blind
nRF93M1 (or similar) cellular gateway on the same radio group. Each micro:bit
derives its own OSCORE keys from a **class code** created on your Bitrelay
server (`POST /api/microbit/classes`).

## Use as an extension

In the [MakeCode editor](https://makecode.microbit.org/) open **Extensions** and paste
the repository URL of the published `pxt-bitrelay` package (MakeCode expects `pxt.json`
at the repository root). The project needs a micro:bit **V2** (the OSCORE crypto is C++,
compiled by MakeCode on download). The simulator runs the program without transmitting
radio frames.

The `bitrelay start class` block takes the **class code** shown once when you create
a class in the teacher UI (about 42 base32 characters), not the 4-hex class id.

## Blocks

- `bitrelay start class … group …` — decode class code, derive OSCORE context, listen for `'K'` responses
- `bitrelay send name = value` — POST `/t` telemetry as a compact `'J'` radio frame (≤61 B, name ≤15 chars)
- `bitrelay connected?` — true after a verified downlink in the last 2 minutes
- `on bitrelay command name value` / `on bitrelay text name text` — commands sent from the
  teacher UI, delivered with the reply to the next reading and acknowledged automatically.
  Keep names and values short (about 28 bytes together).

- `bitrelay bridge || group …` — turn this micro:bit into a **USB bridge** instead of a
  student device: it forwards every student `'J'` frame it hears to the computer or phone
  it is plugged into, and transmits the `'K'` replies. It holds no keys (frames are
  end-to-end OSCORE). A prebuilt hex is served as `/bitrelay-bridge.hex`; the project is
  `makecode/bridge/`. Do not combine with `bitrelay start`.

  USB serial line protocol (115200 8N1, one `\n`-terminated line each):
  bridge → host `J <hex frame> <rssi>` and `I <version> <group>`; host → bridge
  `K <hex frame>` (≤61 bytes), `G <0..255>` (set group, answers `I`) and `?` (answers `I`).
  Other lines are ignored. The bridge reads CODAL datagrams directly because
  `radio.readRawPacket` zero-pads and loses the frame length, which the server needs.
  `test/bridge-host.py` is a desktop host (pyserial) that relays to `POST /api/microbit/relay`.

The extension owns `radio.onDataReceived`, so it cannot be combined with standard
`on radio received` blocks. It uses radio band 7, matching the gateway default.

## Build locally

The `jc_*.cpp` files and headers are generated from `core-c/` (`make pxt`), so edit
the C core there and sync before building.

```bash
npx makecode@1.3.6 build
```

The extension sets `MICROBIT_RADIO_MAX_PACKET_SIZE=64`; the gateway must use the same
`CONFIG_APP_MBIT_RADIO_MAXLEN`.

## Security note

Anyone with the class code can impersonate any serial in that class on the radio link.
Protect class codes like shared classroom passwords.
