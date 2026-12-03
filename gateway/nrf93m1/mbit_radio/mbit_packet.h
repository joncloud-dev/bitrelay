/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

/* MakeCode radio packets (pxt-common-packages libs/radio/radio.ts), carried as
 * the payload of a CODAL datagram. Pure C so it can be reused by any board.
 *
 *   | 0    | 1..4         | 5..8          | 9..28   |
 *   | type | time (i32LE) | serial (i32LE) | payload |
 */

#ifndef MBIT_PACKET_H_
#define MBIT_PACKET_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bytes of datagram payload that survive the 32-byte radio MAXLEN after the
 * 3-byte CODAL header (version, group, protocol). */
#define MBIT_PAYLOAD_MAX 29

#define MBIT_NAME_MAX 8
#define MBIT_STRING_MAX 19

enum mbit_packet_type {
	MBIT_PACKET_NUMBER = 0,
	MBIT_PACKET_VALUE = 1,
	MBIT_PACKET_STRING = 2,
	MBIT_PACKET_BUFFER = 3,
	MBIT_PACKET_DOUBLE = 4,
	MBIT_PACKET_DOUBLE_VALUE = 5,
};

struct mbit_packet {
	enum mbit_packet_type type;
	uint32_t time_ms;
	/* 0 unless the sender called radio.setTransmitSerialNumber(true). */
	uint32_t serial;
	/* NUMBER, VALUE, DOUBLE, DOUBLE_VALUE */
	double number;
	/* VALUE, DOUBLE_VALUE */
	char name[MBIT_NAME_MAX + 1];
	/* STRING (NUL-terminated) and BUFFER (raw) */
	uint8_t data[MBIT_STRING_MAX + 1];
	uint8_t data_len;
};

/* Decode a datagram payload. Returns 0, or -EINVAL for an unknown type or a
 * length field that runs past the payload. */
int mbit_packet_decode(const uint8_t *payload, size_t len, struct mbit_packet *pkt);

/* Encode into a MBIT_PAYLOAD_MAX-byte buffer, zero-filled like MakeCode does.
 * Names and strings are truncated to their MakeCode limits. VALUE/NUMBER are
 * chosen over the DOUBLE variants when the number is an exact int32, as
 * radio.sendValue() and radio.sendNumber() do. Returns the encoded length. */
size_t mbit_packet_encode(const struct mbit_packet *pkt, uint8_t payload[MBIT_PAYLOAD_MAX]);

bool mbit_packet_is_int(double number);

#ifdef __cplusplus
}
#endif

#endif /* MBIT_PACKET_H_ */
