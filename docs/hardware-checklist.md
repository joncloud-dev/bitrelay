# Hardware verification checklist

Use this list when micro:bits and an nRF93M1 DK are available. No hardware was used for the initial Bitrelay split.

## micro:bit (MakeCode)

- [ ] Flash a class hex with `bitrelay start` and the real class code; `bitrelay connected?` goes true after a gateway flush.
- [ ] `bitrelay send` publishes telemetry visible in the teacher UI within one flush interval.
- [ ] Shadow command (short name/value) arrives on the next uplink and runs `on bitrelay command` / `on bitrelay text`.
- [ ] Reflash a device, confirm server rejects it until **Reset**; after reset, device registers with a new generation.

## Gateway (nRF93M1 DK)

- [ ] `west build` for your board with `CONFIG_APP_MBIT_GATEWAY=y` and `CONFIG_APP_MBIT_RADIO_MAXLEN=64`.
- [ ] Gateway registers via device provisioning; CoAP `POST /g` returns `'K'` frames for children in range.
- [ ] Rate limit: burst more than `MICROBIT_GATEWAY_BATCHES_PER_MIN` batches; server returns 4.29 or drops class frames.

## Radio

- [ ] Classroom group matches on all micro:bits and the DK radio module.
- [ ] Frames stay ≤ 61 bytes payload (64 B CODAL max).

## Multi-tenant (managed mode only)

- [ ] Teacher A cannot list or command teacher B's class devices via the UI API.
- [ ] Gateway claim flow links an provisioned gateway device to the correct school.