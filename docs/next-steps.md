# Next steps

Planned follow-ups that were intentionally left out of the initial Bitrelay split.

## Do next (high priority)

### 1. Teacher-configurable radio group and band

#### Current behavior
- A single gateway forwards frames from **multiple classes** at once as long as they share the gateway's radio `group` (default `0`) and `band` (default `7`, 2407 MHz). The gateway is class-agnostic; the server decrypts and routes each `'J'` frame by child serial + class key, and micro:bits only accept `'K'` replies that authenticate with their own class key and pending PIV.
- **MakeCode ([pxt-bitrelay](https://github.com/joncloud-dev/pxt-bitrelay) `bitrelay.ts`):** `group` is already an optional parameter on `bitrelay start class <code...> [group <0..255>]`. `band` is fixed at `7` (can be overridden today by calling MakeCode's `radio set frequency band` block after `bitrelay start`).
- **Gateway (`gateway/nrf93m1/mbit_radio/`):** `CONFIG_APP_MBIT_RADIO_GROUP` (`0`) and `CONFIG_APP_MBIT_RADIO_BAND` (`7`) are compile-time defaults. Hot-switching exists in the driver (`mbit_radio_set_group` / `mbit_radio_set_band`) and serial shell (`mbit group`, `mbit band`), but changes do **not** persist across reboots and are not wired to the cloud shadow.

#### What to build
1. **Gateway firmware:** Handle `radio_group` (`0..255`) and `radio_band` (`0..83`) in the gateway's own `device_shadows` desired state, apply them via `mbit_radio_set_group()` / `mbit_radio_set_band()`, persist them in Zephyr NVS/`settings` across reboots, and report the active values back in shadow reported state.
2. **Server & teacher UI:** Add an admin-only endpoint in `server/pb_hooks/bitrelay.pb.js` and controls on the Gateways panel in `server/pb_public/index.html` to update a claimed gateway's desired `radio_group` / `radio_band` (and display its reported values).
3. **MakeCode extension:** Optionally expose `band` alongside `group` on `bitrelay.start` (or keep `band` fixed at `7` in the UI and only surface `group`, which is usually enough to separate adjacent rooms unless there is local 2.4 GHz interference).
4. **Optional gateway-to-school scoping:** Today the gateway relay forwards any valid `'J'` frame in radio range (end-to-end encrypted, so neighboring schools cannot read or spoof traffic). If needed, enforce or log `gateway.school == class.school` in the relay path.

### 2. USB + WebSerial browser bridge (no cellular gateway)

- Run a bridge using a single micro:bit plugged into a teacher's computer over USB running a simple radio-to-serial forwarder sketch.
- Use the browser's **WebSerial API** in the teacher UI to read incoming `'J'` frames from USB serial, POST batches to an HTTPS `/g` endpoint, and write returned `'K'` frames back over serial to be broadcast on radio.
- Because micro:bit frames are end-to-end OSCORE-protected between each student micro:bit and the server, a normal authenticated teacher session can authorize the HTTPS `/g` bridge endpoint without needing a provisioned cellular gateway identity.

---

## Later (further down the road)

### 3. Billing for the managed version

- Integrate Stripe via `server/pb_hooks/` (checkout session creation, customer portal redirect, and signed webhook handler).
- Map Stripe subscription tiers to `schools.plan`, `schools.max_classes`, and `schools.max_devices` (already enforced by the `onRecordCreate` hooks in `bitrelay.pb.js`).

### 4. Feide / SSO login

- Configure OIDC/OAuth2 provider support (starting with Feide for Norwegian schools) on the `users` auth collection in PocketBase.
- Map school/organization claims to `schools` and `memberships` (auto-joining or creating a school on first sign-in) and add the SSO button to `server/pb_public/index.html`.
