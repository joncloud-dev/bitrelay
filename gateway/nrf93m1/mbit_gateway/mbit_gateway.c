/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <oscore_cloud/cbor.h>
#include <oscore_cloud/cloud_client.h>

#include "mbit_radio.h"
#include "mbit_gateway.h"

LOG_MODULE_REGISTER(mbit_gateway, CONFIG_APP_MBIT_GATEWAY_LOG_LEVEL);

#define GW_MAX_FRAMES 16
#define GW_BODY_MAX   2048

struct gw_pending {
	uint8_t len;
	uint8_t frame[MBIT_RADIO_DATAGRAM_MAX];
	int8_t rssi;
	int64_t rx_ms;
};

K_MSGQ_DEFINE(gw_queue, sizeof(struct gw_pending), CONFIG_APP_MBIT_GATEWAY_QUEUE_LEN, 4);

static void (*first_frame_cb)(void);

/* oscore_cloud's cbor_write_bstr() only handles len < 24; Bitrelay frames are
 * up to MBIT_RADIO_DATAGRAM_MAX. */
static size_t write_bstr(uint8_t *p, const uint8_t *b, size_t len)
{
	if (len < 24) {
		return cbor_write_bstr(p, b, len);
	}

	size_t h = cbor_write_uint(p, len);

	p[0] = (uint8_t)((p[0] & 0x1fU) | 0x40U);
	memcpy(p + h, b, len);
	return h + len;
}

static void rx_cb(const struct mbit_radio_rx *rx)
{
	struct gw_pending item;

	if (rx->len < 1 || rx->payload[0] != 'J') {
		return;
	}
	if (rx->len > MBIT_RADIO_DATAGRAM_MAX) {
		return;
	}

	item.len = rx->len;
	memcpy(item.frame, rx->payload, rx->len);
	item.rssi = rx->rssi;
	item.rx_ms = k_uptime_get();

	bool was_empty = k_msgq_num_used_get(&gw_queue) == 0;

	if (k_msgq_put(&gw_queue, &item, K_NO_WAIT) != 0) {
		LOG_DBG("gateway queue full, dropping classroom frame");
		return;
	}
	if (was_empty && first_frame_cb) {
		first_frame_cb();
	}
}

static size_t encode_gateway_request(uint8_t *buf, size_t bufsz, const struct gw_pending *items, size_t n)
{
	size_t off = 0;
	size_t wrote;

	if (n == 0 || n > GW_MAX_FRAMES) {
		return 0;
	}

	wrote = cbor_write_array_header(buf + off, n);
	off += wrote;

	for (size_t i = 0; i < n; i++) {
		const struct gw_pending *p = &items[i];
		uint64_t age_ms = (uint64_t)MAX(0, k_uptime_get() - p->rx_ms);

		wrote = cbor_write_map_header(buf + off, 3);
		off += wrote;

		wrote = cbor_write_tstr(buf + off, "a", 1);
		off += wrote;
		wrote = cbor_write_uint(buf + off, age_ms);
		off += wrote;

		wrote = cbor_write_tstr(buf + off, "f", 1);
		off += wrote;
		wrote = write_bstr(buf + off, p->frame, p->len);
		off += wrote;

		wrote = cbor_write_tstr(buf + off, "r", 1);
		off += wrote;
		wrote = cbor_write_int(buf + off, p->rssi);
		off += wrote;

		if (off > bufsz) {
			return 0;
		}
	}

	return off;
}

static int apply_gateway_response(const uint8_t *body, size_t body_len)
{
	struct cbor_reader r;
	uint8_t major;
	uint64_t n;
	int sent = 0;

	cbor_reader_init(&r, body, body_len);
	if (cbor_read_head(&r, &major, &n) != 0 || major != CBOR_MAJOR_ARRAY) {
		return -EINVAL;
	}

	for (uint64_t i = 0; i < n; i++) {
		uint64_t serial = 0;
		const uint8_t *frame = NULL;
		size_t frame_len = 0;
		uint64_t map_entries;
		uint64_t v;

		if (cbor_read_head(&r, &major, &map_entries) != 0 || major != CBOR_MAJOR_MAP) {
			return -EINVAL;
		}

		for (uint64_t e = 0; e < map_entries; e++) {
			uint64_t klen;
			char key[4];

			if (cbor_read_head(&r, &major, &klen) != 0 || major != CBOR_MAJOR_TSTR ||
			    klen > 3 || r.pos + klen > r.len) {
				return -EINVAL;
			}
			memcpy(key, r.buf + r.pos, klen);
			key[klen] = '\0';
			r.pos += klen;

			if (cbor_read_head(&r, &major, &v) != 0) {
				return -EINVAL;
			}
			if (strcmp(key, "f") == 0 && major == CBOR_MAJOR_BSTR) {
				if (r.pos + v > r.len) {
					return -EINVAL;
				}
				frame = r.buf + r.pos;
				frame_len = v;
				r.pos += v;
			} else if (strcmp(key, "s") == 0 && major == CBOR_MAJOR_UINT) {
				serial = v;
			} else if (major == CBOR_MAJOR_BSTR || major == CBOR_MAJOR_TSTR) {
				if (r.pos + v > r.len) {
					return -EINVAL;
				}
				r.pos += v;
			} else if (major == CBOR_MAJOR_ARRAY || major == CBOR_MAJOR_MAP) {
				if (cbor_skip(&r) != 0) {
					return -EINVAL;
				}
			}
		}

		if (frame == NULL || frame_len == 0 || frame_len > MBIT_RADIO_DATAGRAM_MAX) {
			continue;
		}
		if (frame[0] != 'K') {
			LOG_WRN("downlink serial %08llx: bad magic", (unsigned long long)serial);
			continue;
		}
		if (mbit_radio_send(frame, frame_len) == 0) {
			sent++;
			LOG_INF("tx Bitrelay response %u B for serial %08llx", (unsigned)frame_len,
				(unsigned long long)serial);
		}
	}

	return sent > 0 ? 0 : -ENOENT;
}

int mbit_gateway_init(void (*on_first_frame)(void))
{
	first_frame_cb = on_first_frame;
	mbit_radio_set_rx_cb(rx_cb);
#if IS_ENABLED(CONFIG_APP_MBIT_RADIO_AUTOSTART)
	int err = mbit_radio_start();

	if (err) {
		LOG_WRN("mbit_radio_start: %d", err);
		return err;
	}
#endif
	LOG_INF("Bitrelay gateway relay armed (queue %d)", CONFIG_APP_MBIT_GATEWAY_QUEUE_LEN);
	return 0;
}

uint32_t mbit_gateway_pending_count(void)
{
	return k_msgq_num_used_get(&gw_queue);
}

int mbit_gateway_flush(void)
{
	struct gw_pending batch[GW_MAX_FRAMES];
	size_t n = 0;
	static uint8_t body[GW_BODY_MAX];
	size_t body_len;
	struct coap_oscore_response resp;
	int err;

	while (n < GW_MAX_FRAMES && k_msgq_get(&gw_queue, &batch[n], K_NO_WAIT) == 0) {
		n++;
	}
	if (n == 0) {
		return 0;
	}

	body_len = encode_gateway_request(body, sizeof(body), batch, n);
	if (body_len == 0) {
		LOG_ERR("encode POST /g failed");
		return -EMSGSIZE;
	}

	LOG_INF("POST /g with %u frame(s), %u B CBOR", (unsigned)n, (unsigned)body_len);
	err = cloud_client_oscore_post("g", body, body_len, &resp);
	if (err) {
		LOG_WRN("POST /g failed: %d", err);
		return err;
	}

	if (resp.code >= 0x80 || resp.payload == NULL || resp.payload_len == 0) {
		LOG_WRN("POST /g response %u, no CBOR", resp.code);
		return 0;
	}

	err = apply_gateway_response(resp.payload, resp.payload_len);
	if (err && err != -ENOENT) {
		LOG_WRN("POST /g downlink decode: %d", err);
	}

	return 0;
}