# Bitrelay — micro:bit classroom IoT

Bitrelay is an open add-on for the [iotcore](https://github.com/joncloud-dev/oscore-server) server binary:
multi-tenant **schools**, **classes**, teacher UI, MakeCode extension, portable OSCORE C core,
and nRF93M1 gateway modules.

## Quick start (self-hosted)

1. Install the published iotcore Docker image (see `deploy/docker-compose.yml`).
2. Mount this repository's `server/` directories:
   - `pb_hooks`, `pb_migrations`, `pb_public`
3. Set `PB_OSCORE_KEK` (`openssl rand -hex 32`) and optionally `BITRELAY_SINGLE_TENANT=1`.
4. Open `http://localhost:8090/` for the teacher UI (served from `pb_public`).
5. Flash micro:bits with the MakeCode extension: in the MakeCode editor, **Extensions** → paste `https://github.com/joncloud-dev/pxt-bitrelay`.
6. Point an nRF93M1 DK at your server with the firmware in `gateway/nrf93m1/`.

## Repository layout

| Path | Purpose |
|------|---------|
| `server/` | PocketBase add-on (hooks, migrations, teacher UI) |
| `makecode/` | MakeCode example + USB bridge projects (the extension itself is [joncloud-dev/pxt-bitrelay](https://github.com/joncloud-dev/pxt-bitrelay)) |
| `core-c/` | Portable OSCORE/frame implementation + host tests |
| `gateway/nrf93m1/` | Zephyr `mbit_radio` + `mbit_gateway` modules |
| `deploy/` | Docker Compose and Fly.io template (**not** the production `oscore-poc` app) |
| `docs/` | Teacher, self-hosting, privacy, hardware checklist |
| `testvectors/` | Shared crypto/frame test vectors (Go cross-tests) |

## License

MIT for everything in this repository. The iotcore server binary remains under its separate binary license.