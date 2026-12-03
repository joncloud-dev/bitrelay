# Self-hosting for schools

Bitrelay is an add-on; the **iotcore** server binary is free to run for any number of devices under its binary license. You may not resell the binary itself as a generic IoT platform, but running it for your own school is permitted.

## Steps

1. Generate `PB_OSCORE_KEK`: `openssl rand -hex 32`
2. Run `deploy/docker-compose.yml` from this repo.
3. Set `BITRELAY_SINGLE_TENANT=1` so the first registered user becomes admin of a single school.
4. Create teacher accounts in PocketBase **users** (or use invites you add later).
5. Open the teacher UI at `/index.html` (default `pb_public`).
6. Provision the cellular gateway with the server's superuser/provision tools, then **claim** it to your school via `POST /api/bitrelay/claim-gateway`.

## CoAP / firewall

UDP **5683** must reach the server from the gateway's cellular APN. On Fly.io or cloud VMs, allocate a **public IPv4** for UDP.