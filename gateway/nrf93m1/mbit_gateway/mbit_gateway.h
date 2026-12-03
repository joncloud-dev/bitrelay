/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

/* Blind relay of micro:bit Bitrelay radio frames (POST /g on the OSCORE cloud
 * client) and retransmission of the server's 'K' responses on the radio.
 * See sdk/protocol/MICROBIT-CLASSROOM-E2E.md. */

#ifndef MBIT_GATEWAY_H_
#define MBIT_GATEWAY_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Register the radio RX hook and optionally start listening. on_first_frame
 * runs on the radio RX path when a frame lands in an empty queue, so the
 * owner can schedule a prompt flush; it must not block. */
int mbit_gateway_init(void (*on_first_frame)(void));

/** Drain the RX queue (up to 16 frames) and POST /g. Must run on the cloud
 * module thread only. Returns 0 when the exchange succeeded or the queue was
 * empty; a negative errno on a hard failure talking to the server. */
int mbit_gateway_flush(void);

/** Frames waiting for the next flush. */
uint32_t mbit_gateway_pending_count(void);

#ifdef __cplusplus
}
#endif

#endif /* MBIT_GATEWAY_H_ */