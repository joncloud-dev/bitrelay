# nRF93M1 classroom gateway modules

Zephyr modules extracted from the joncloud nRF93M1 PPP application:

- `mbit_radio/` — CODAL-compatible micro:bit datagram RX (MAXLEN 64).
- `mbit_gateway/` — queues `'J'` frames and flushes `POST /g` over OSCORE when the cloud link is up.

## Integration

Add these directories to your west manifest or `EXTRA_ZEPHYR_MODULES`, then in `prj.conf`:

```
CONFIG_APP_MBIT_RADIO=y
CONFIG_APP_MBIT_RADIO_MAXLEN=64
CONFIG_APP_MBIT_RADIO_AUTOSTART=y
CONFIG_APP_MBIT_GATEWAY=y
CONFIG_APP_MBIT_GATEWAY_FLUSH_INTERVAL_SECONDS=15
```

Set the cloud server host through your existing PPP/OSCORE client Kconfig or shell — point it at **your** self-hosted CoAP endpoint, not production joncloud unless you intend to use that stack.

## Build-only check (no hardware in CI)

```bash
west build -b nrf9151dk_nrf9151 your_app
```