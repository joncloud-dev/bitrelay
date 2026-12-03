/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

/* Raw RADIO driver speaking the BBC micro:bit (CODAL MicroBitRadio) datagram
 * link: Nordic 1 Mbit, base address "uBit", radio group as the address prefix,
 * CRC16, data whitening, configurable MAXLEN (default 64). */

#ifndef MBIT_RADIO_H_
#define MBIT_RADIO_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mbit_packet.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Largest datagram payload (version/group/protocol excluded). */
#define MBIT_RADIO_DATAGRAM_MAX (CONFIG_APP_MBIT_RADIO_MAXLEN - 3)

struct mbit_radio_rx {
	uint8_t payload[MBIT_RADIO_DATAGRAM_MAX];
	uint8_t len;
	int8_t rssi;
};

struct mbit_radio_stats {
	uint32_t rx_ok;
	uint32_t rx_crc_error;
	/* CRC-valid frames that are not a version-1 CODAL datagram. */
	uint32_t rx_not_datagram;
	/* Frames lost because the RX queue was full. */
	uint32_t rx_dropped;
	uint32_t tx;
};

/* Called from the system workqueue for every received datagram. */
typedef void (*mbit_radio_rx_cb_t)(const struct mbit_radio_rx *rx);

int mbit_radio_start(void);
int mbit_radio_stop(void);
bool mbit_radio_is_running(void);

/* Both take effect immediately, also while receiving. */
int mbit_radio_set_group(uint8_t group);
int mbit_radio_set_band(uint8_t band);
uint8_t mbit_radio_group(void);
uint8_t mbit_radio_band(void);

/* Transmit one datagram payload, then resume receiving. Starts the radio if
 * needed. len must not exceed MBIT_RADIO_DATAGRAM_MAX. */
int mbit_radio_send(const uint8_t *payload, size_t len);

void mbit_radio_set_rx_cb(mbit_radio_rx_cb_t cb);
void mbit_radio_stats_get(struct mbit_radio_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* MBIT_RADIO_H_ */
