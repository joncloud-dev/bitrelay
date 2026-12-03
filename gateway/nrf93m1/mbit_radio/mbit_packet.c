/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include "mbit_packet.h"

#define PREFIX_LEN 9
#define VALUE_NAME_OFFSET 13
#define DOUBLE_VALUE_NAME_OFFSET 17

static uint32_t get_u32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static void put_u32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static double get_f64(const uint8_t *p)
{
	uint64_t bits = (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
	double d;

	memcpy(&d, &bits, sizeof(d));
	return d;
}

static void put_f64(uint8_t *p, double d)
{
	uint64_t bits;

	memcpy(&bits, &d, sizeof(bits));
	put_u32(p, (uint32_t)bits);
	put_u32(p + 4, (uint32_t)(bits >> 32));
}

/* A [len][bytes] field at offset; fails if it runs past the payload. */
static int get_field(const uint8_t *payload, size_t len, size_t offset, size_t max,
		     uint8_t *out, uint8_t *out_len)
{
	if (offset >= len) {
		return -EINVAL;
	}

	size_t n = payload[offset];

	if (n > max || offset + 1 + n > len) {
		return -EINVAL;
	}

	memcpy(out, &payload[offset + 1], n);
	*out_len = (uint8_t)n;
	return 0;
}

static int get_name(const uint8_t *payload, size_t len, size_t offset, struct mbit_packet *pkt)
{
	uint8_t n;
	int err = get_field(payload, len, offset, MBIT_NAME_MAX, (uint8_t *)pkt->name, &n);

	if (err) {
		return err;
	}

	pkt->name[n] = '\0';
	return 0;
}

int mbit_packet_decode(const uint8_t *payload, size_t len, struct mbit_packet *pkt)
{
	int err = 0;

	memset(pkt, 0, sizeof(*pkt));

	if (len < PREFIX_LEN) {
		return -EINVAL;
	}

	pkt->type = (enum mbit_packet_type)payload[0];
	pkt->time_ms = get_u32(&payload[1]);
	pkt->serial = get_u32(&payload[5]);

	switch (pkt->type) {
	case MBIT_PACKET_NUMBER:
		if (len < PREFIX_LEN + 4) {
			return -EINVAL;
		}
		pkt->number = (int32_t)get_u32(&payload[PREFIX_LEN]);
		break;
	case MBIT_PACKET_VALUE:
		if (len < PREFIX_LEN + 4) {
			return -EINVAL;
		}
		pkt->number = (int32_t)get_u32(&payload[PREFIX_LEN]);
		err = get_name(payload, len, VALUE_NAME_OFFSET, pkt);
		break;
	case MBIT_PACKET_DOUBLE:
		if (len < PREFIX_LEN + 8) {
			return -EINVAL;
		}
		pkt->number = get_f64(&payload[PREFIX_LEN]);
		break;
	case MBIT_PACKET_DOUBLE_VALUE:
		if (len < PREFIX_LEN + 8) {
			return -EINVAL;
		}
		pkt->number = get_f64(&payload[PREFIX_LEN]);
		err = get_name(payload, len, DOUBLE_VALUE_NAME_OFFSET, pkt);
		break;
	case MBIT_PACKET_STRING:
		err = get_field(payload, len, PREFIX_LEN, MBIT_STRING_MAX, pkt->data,
				&pkt->data_len);
		pkt->data[pkt->data_len] = '\0';
		break;
	case MBIT_PACKET_BUFFER:
		err = get_field(payload, len, PREFIX_LEN, MBIT_STRING_MAX, pkt->data,
				&pkt->data_len);
		break;
	default:
		return -EINVAL;
	}

	return err;
}

bool mbit_packet_is_int(double number)
{
	return number >= INT32_MIN && number <= INT32_MAX && number == (double)(int32_t)number;
}

static size_t put_field(uint8_t *payload, size_t offset, const uint8_t *src, size_t n, size_t max)
{
	if (n > max) {
		n = max;
	}
	payload[offset] = (uint8_t)n;
	memcpy(&payload[offset + 1], src, n);
	return offset + 1 + n;
}

size_t mbit_packet_encode(const struct mbit_packet *pkt, uint8_t payload[MBIT_PAYLOAD_MAX])
{
	enum mbit_packet_type type = pkt->type;
	bool is_int = mbit_packet_is_int(pkt->number);
	size_t name_len = strnlen(pkt->name, sizeof(pkt->name));
	size_t end;

	if (type == MBIT_PACKET_VALUE && !is_int) {
		type = MBIT_PACKET_DOUBLE_VALUE;
	} else if (type == MBIT_PACKET_NUMBER && !is_int) {
		type = MBIT_PACKET_DOUBLE;
	}

	memset(payload, 0, MBIT_PAYLOAD_MAX);
	payload[0] = (uint8_t)type;
	put_u32(&payload[1], pkt->time_ms);
	put_u32(&payload[5], pkt->serial);

	switch (type) {
	case MBIT_PACKET_NUMBER:
		put_u32(&payload[PREFIX_LEN], (uint32_t)(int32_t)pkt->number);
		end = PREFIX_LEN + 4;
		break;
	case MBIT_PACKET_VALUE:
		put_u32(&payload[PREFIX_LEN], (uint32_t)(int32_t)pkt->number);
		end = put_field(payload, VALUE_NAME_OFFSET, (const uint8_t *)pkt->name, name_len,
				MBIT_NAME_MAX);
		break;
	case MBIT_PACKET_DOUBLE:
		put_f64(&payload[PREFIX_LEN], pkt->number);
		end = PREFIX_LEN + 8;
		break;
	case MBIT_PACKET_DOUBLE_VALUE:
		put_f64(&payload[PREFIX_LEN], pkt->number);
		end = put_field(payload, DOUBLE_VALUE_NAME_OFFSET, (const uint8_t *)pkt->name,
				name_len, MBIT_NAME_MAX);
		break;
	case MBIT_PACKET_STRING:
	case MBIT_PACKET_BUFFER:
	default:
		end = put_field(payload, PREFIX_LEN, pkt->data, pkt->data_len, MBIT_STRING_MAX);
		break;
	}

	return end;
}
