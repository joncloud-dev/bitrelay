/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/irq.h>
#include <zephyr/device.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/logging/log.h>
#include <nrfx.h>
#include <hal/nrf_clock.h>
#include <hal/nrf_radio.h>
#include <nrf_sys_event.h>

#include "mbit_radio.h"

LOG_MODULE_REGISTER(mbit_radio, CONFIG_APP_MBIT_RADIO_LOG_LEVEL);

/* CODAL MicroBitRadio constants (codal-microbit-v2 MicroBitRadio.h/.cpp). */
#define MBIT_BASE_ADDRESS 0x75626974 /* "ubit" */
#define MBIT_MAXLEN CONFIG_APP_MBIT_RADIO_MAXLEN
#define MBIT_DATAGRAM_MAX (MBIT_MAXLEN - MBIT_HEADER_LEN)
#define MBIT_HEADER_LEN 3 /* version, group, protocol (after the length byte) */
#define MBIT_VERSION 1
#define MBIT_PROTOCOL_DATAGRAM 1
#define MBIT_CRC_POLY 0x11021
#define MBIT_CRC_INIT 0xFFFF
/* nRF52 DATAWHITEIV = 0x18 with bit 6 hard-wired to 1; the nRF54L DATAWHITE
 * IV field has no hard-wired bit, so set it explicitly. */
#define MBIT_WHITEIV (0x40 | 0x18)
#define MBIT_WHITEPOLY 0x89

#define RADIO_IRQN RADIO_0_IRQn
#define RADIO_IRQ_PRIO 2
#define DISABLE_TIMEOUT_US 1000
#define TX_TIMEOUT_US 3000

#define CLK_DEV DEVICE_DT_GET_ONE(nordic_nrf_clock_xo)

/* Length byte plus MAXLEN bytes: the most the RADIO DMA writes. */
struct mbit_frame {
	uint8_t length;
	uint8_t version;
	uint8_t group;
	uint8_t protocol;
	uint8_t payload[MBIT_DATAGRAM_MAX];
} __packed;

BUILD_ASSERT(sizeof(struct mbit_frame) == 1 + MBIT_MAXLEN);
BUILD_ASSERT(MBIT_DATAGRAM_MAX >= MBIT_PAYLOAD_MAX);

static struct mbit_frame rx_frame;
static struct mbit_frame tx_frame;

K_MSGQ_DEFINE(rx_msgq, sizeof(struct mbit_radio_rx), CONFIG_APP_MBIT_RADIO_RX_QUEUE_LEN, 4);

static K_MUTEX_DEFINE(radio_lock);
static bool running;
static uint8_t group = CONFIG_APP_MBIT_RADIO_GROUP;
static uint8_t band = CONFIG_APP_MBIT_RADIO_BAND;
static struct mbit_radio_stats stats;
static mbit_radio_rx_cb_t rx_cb;

static void rx_work_fn(struct k_work *work);
static K_WORK_DEFINE(rx_work, rx_work_fn);

static void radio_isr(const void *arg)
{
	ARG_UNUSED(arg);

	if (nrf_radio_event_check(NRF_RADIO, NRF_RADIO_EVENT_CRCERROR)) {
		nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_CRCERROR);
		stats.rx_crc_error++;
	}

	if (!nrf_radio_event_check(NRF_RADIO, NRF_RADIO_EVENT_CRCOK)) {
		return;
	}
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_CRCOK);

	/* The PHYEND_START short is already receiving into rx_frame again, but
	 * the next frame's first byte lands only after a ramp-up, preamble and
	 * address, far longer than this copy takes. */
	uint8_t length = MIN(rx_frame.length, MBIT_MAXLEN);

	if (length < MBIT_HEADER_LEN || rx_frame.version != MBIT_VERSION ||
	    rx_frame.protocol != MBIT_PROTOCOL_DATAGRAM) {
		stats.rx_not_datagram++;
		return;
	}

	struct mbit_radio_rx rx = {
		.len = length - MBIT_HEADER_LEN,
		.rssi = -(int8_t)nrf_radio_rssi_sample_get(NRF_RADIO),
	};

	memcpy(rx.payload, rx_frame.payload, rx.len);

	if (k_msgq_put(&rx_msgq, &rx, K_NO_WAIT)) {
		stats.rx_dropped++;
		return;
	}

	stats.rx_ok++;
	k_work_submit(&rx_work);
}

static void log_rx(const struct mbit_radio_rx *rx)
{
	struct mbit_packet pkt;

	if (mbit_packet_decode(rx->payload, rx->len, &pkt)) {
		if (rx->len > 0 && (rx->payload[0] == 'J' || rx->payload[0] == 'K')) {
			LOG_INF("rx %u B classroom frame, rssi %d", rx->len, rx->rssi);
			LOG_HEXDUMP_INF(rx->payload, rx->len, "bitrelay");
		} else {
			LOG_INF("rx %u B, rssi %d: not a MakeCode packet (type %u)", rx->len,
				rx->rssi, rx->len ? rx->payload[0] : 0);
		}
		return;
	}

	switch (pkt.type) {
	case MBIT_PACKET_NUMBER:
	case MBIT_PACKET_DOUBLE:
		LOG_INF("rx serial %08x t=%u rssi %d: number %g", pkt.serial, pkt.time_ms,
			rx->rssi, pkt.number);
		break;
	case MBIT_PACKET_VALUE:
	case MBIT_PACKET_DOUBLE_VALUE:
		LOG_INF("rx serial %08x t=%u rssi %d: %s = %g", pkt.serial, pkt.time_ms, rx->rssi,
			pkt.name, pkt.number);
		break;
	case MBIT_PACKET_STRING:
		LOG_INF("rx serial %08x t=%u rssi %d: string \"%s\"", pkt.serial, pkt.time_ms,
			rx->rssi, (const char *)pkt.data);
		break;
	case MBIT_PACKET_BUFFER:
		LOG_INF("rx serial %08x t=%u rssi %d: buffer %u B", pkt.serial, pkt.time_ms,
			rx->rssi, pkt.data_len);
		LOG_HEXDUMP_DBG(pkt.data, pkt.data_len, "buffer");
		break;
	}
}

static void rx_work_fn(struct k_work *work)
{
	struct mbit_radio_rx rx;

	ARG_UNUSED(work);

	while (k_msgq_get(&rx_msgq, &rx, K_NO_WAIT) == 0) {
		if (IS_ENABLED(CONFIG_APP_MBIT_RADIO_LOG_RX)) {
			log_rx(&rx);
		}
		if (rx_cb) {
			rx_cb(&rx);
		}
	}
}

static int wait_event(nrf_radio_event_t event, uint32_t timeout_us)
{
	while (!nrf_radio_event_check(NRF_RADIO, event)) {
		if (timeout_us-- == 0) {
			return -ETIMEDOUT;
		}
		k_busy_wait(1);
	}
	nrf_radio_event_clear(NRF_RADIO, event);
	return 0;
}

static int radio_disable(void)
{
	nrf_radio_shorts_set(NRF_RADIO, 0);
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_DISABLED);
	nrf_radio_task_trigger(NRF_RADIO, NRF_RADIO_TASK_DISABLE);
	return wait_event(NRF_RADIO_EVENT_DISABLED, DISABLE_TIMEOUT_US);
}

static void radio_rx_enable(void)
{
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_CRCOK);
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_CRCERROR);
	nrf_radio_packetptr_set(NRF_RADIO, &rx_frame);
	nrf_radio_shorts_set(NRF_RADIO, NRF_RADIO_SHORT_READY_START_MASK |
					NRF_RADIO_SHORT_ADDRESS_RSSISTART_MASK |
					NRF_RADIO_SHORT_PHYEND_START_MASK);
	nrf_radio_task_trigger(NRF_RADIO, NRF_RADIO_TASK_RXEN);
}

static void radio_configure(void)
{
	nrf_radio_txpower_set(NRF_RADIO, NRF_RADIO_TXPOWER_POS4DBM);
	nrf_radio_frequency_set(NRF_RADIO, 2400 + band);
	nrf_radio_mode_set(NRF_RADIO, NRF_RADIO_MODE_NRF_1MBIT);

	nrf_radio_base0_set(NRF_RADIO, MBIT_BASE_ADDRESS);
	nrf_radio_prefix0_set(NRF_RADIO, group);
	nrf_radio_txaddress_set(NRF_RADIO, 0);
	nrf_radio_rxaddresses_set(NRF_RADIO, BIT(0));

	/* 8-bit length field, no S0/S1, 8-bit preamble. */
	NRF_RADIO->PCNF0 = 8 << RADIO_PCNF0_LFLEN_Pos;
	/* Whitening on, 4-byte base address (5-byte address), little endian. */
	NRF_RADIO->PCNF1 = RADIO_PCNF1_WHITEEN_Msk | (4 << RADIO_PCNF1_BALEN_Pos) |
			   (MBIT_MAXLEN << RADIO_PCNF1_MAXLEN_Pos);

	nrf_radio_crc_configure(NRF_RADIO, 2, NRF_RADIO_CRC_ADDR_INCLUDE, MBIT_CRC_POLY);
	nrf_radio_crcinit_set(NRF_RADIO, MBIT_CRC_INIT);

	nrf_radio_datawhiteiv_set(NRF_RADIO, MBIT_WHITEIV);
#if NRF_RADIO_HAS_DATAWHITE
	nrf_radio_datawhite_poly_set(NRF_RADIO, MBIT_WHITEPOLY);
#endif
}

static int clocks_start(void)
{
	int err = nrf_clock_control_request_sync(CLK_DEV, NULL, K_MSEC(100));

	if (err) {
		LOG_ERR("HFXO request failed: %d", err);
		return err;
	}

	/* nRF54L errata 20 (constant latency) and 39 (PLL), as ESB applies
	 * them. Both affect every nRF54L15 revision; the dynamic check reads
	 * FICR, which is secure-only here. */
	if (NRF_ERRATA_STATIC_CHECK(54L, 20)) {
		(void)nrf_sys_event_request_global_constlat();
	}
	if (NRF_ERRATA_STATIC_CHECK(54L, 39)) {
		nrf_clock_task_trigger(NRF_CLOCK, NRF_CLOCK_TASK_PLLSTART);
	}

	return 0;
}

static void clocks_stop(void)
{
	if (NRF_ERRATA_STATIC_CHECK(54L, 39)) {
		nrf_clock_task_trigger(NRF_CLOCK, NRF_CLOCK_TASK_PLLSTOP);
	}
	if (NRF_ERRATA_STATIC_CHECK(54L, 20)) {
		(void)nrf_sys_event_release_global_constlat();
	}
	(void)nrf_clock_control_release(CLK_DEV, NULL);
}

static int start_locked(void)
{
	int err;

	if (running) {
		return 0;
	}

	err = clocks_start();
	if (err) {
		return err;
	}

	irq_disable(RADIO_IRQN);
	(void)radio_disable();
	radio_configure();

	nrf_radio_int_enable(NRF_RADIO, NRF_RADIO_INT_CRCOK_MASK | NRF_RADIO_INT_CRCERROR_MASK);
	NVIC_ClearPendingIRQ(RADIO_IRQN);
	irq_enable(RADIO_IRQN);

	radio_rx_enable();
	running = true;
	LOG_INF("Listening: group %u, band %u (%u MHz)", group, band, 2400 + band);
	return 0;
}

int mbit_radio_start(void)
{
	k_mutex_lock(&radio_lock, K_FOREVER);
	int err = start_locked();

	k_mutex_unlock(&radio_lock);
	return err;
}

int mbit_radio_stop(void)
{
	k_mutex_lock(&radio_lock, K_FOREVER);
	if (running) {
		irq_disable(RADIO_IRQN);
		nrf_radio_int_disable(NRF_RADIO, NRF_RADIO_INT_CRCOK_MASK |
						 NRF_RADIO_INT_CRCERROR_MASK);
		(void)radio_disable();
		clocks_stop();
		running = false;
		LOG_INF("Stopped");
	}
	k_mutex_unlock(&radio_lock);
	return 0;
}

bool mbit_radio_is_running(void)
{
	return running;
}

/* Apply group/band by cycling RX; a no-op until the radio is started. */
static void reconfigure_locked(void)
{
	if (!running) {
		return;
	}

	irq_disable(RADIO_IRQN);
	(void)radio_disable();
	nrf_radio_frequency_set(NRF_RADIO, 2400 + band);
	nrf_radio_prefix0_set(NRF_RADIO, group);
	radio_rx_enable();
	irq_enable(RADIO_IRQN);
}

int mbit_radio_set_group(uint8_t new_group)
{
	k_mutex_lock(&radio_lock, K_FOREVER);
	group = new_group;
	reconfigure_locked();
	k_mutex_unlock(&radio_lock);
	return 0;
}

int mbit_radio_set_band(uint8_t new_band)
{
	if (new_band > 83) {
		return -EINVAL;
	}

	k_mutex_lock(&radio_lock, K_FOREVER);
	band = new_band;
	reconfigure_locked();
	k_mutex_unlock(&radio_lock);
	return 0;
}

uint8_t mbit_radio_group(void)
{
	return group;
}

uint8_t mbit_radio_band(void)
{
	return band;
}

int mbit_radio_send(const uint8_t *payload, size_t len)
{
	int err;

	if (len > MBIT_DATAGRAM_MAX) {
		return -EINVAL;
	}

	k_mutex_lock(&radio_lock, K_FOREVER);

	err = start_locked();
	if (err) {
		goto out;
	}

	memset(&tx_frame, 0, sizeof(tx_frame));
	tx_frame.length = MBIT_HEADER_LEN + (uint8_t)len;
	tx_frame.version = MBIT_VERSION;
	tx_frame.group = 0;
	tx_frame.protocol = MBIT_PROTOCOL_DATAGRAM;
	memcpy(tx_frame.payload, payload, len);

	irq_disable(RADIO_IRQN);
	(void)radio_disable();

	nrf_radio_packetptr_set(NRF_RADIO, &tx_frame);
	nrf_radio_shorts_set(NRF_RADIO, NRF_RADIO_SHORT_READY_START_MASK |
					NRF_RADIO_SHORT_PHYEND_DISABLE_MASK);
	nrf_radio_event_clear(NRF_RADIO, NRF_RADIO_EVENT_DISABLED);
	nrf_radio_task_trigger(NRF_RADIO, NRF_RADIO_TASK_TXEN);
	err = wait_event(NRF_RADIO_EVENT_DISABLED, TX_TIMEOUT_US);
	if (err) {
		LOG_ERR("TX did not complete");
		(void)radio_disable();
	} else {
		stats.tx++;
	}

	radio_rx_enable();
	NVIC_ClearPendingIRQ(RADIO_IRQN);
	irq_enable(RADIO_IRQN);

out:
	k_mutex_unlock(&radio_lock);
	return err;
}

void mbit_radio_set_rx_cb(mbit_radio_rx_cb_t cb)
{
	rx_cb = cb;
}

void mbit_radio_stats_get(struct mbit_radio_stats *out)
{
	unsigned int key = irq_lock();

	*out = stats;
	irq_unlock(key);
}

static int mbit_radio_init(void)
{
	IRQ_CONNECT(RADIO_IRQN, RADIO_IRQ_PRIO, radio_isr, NULL, 0);

	if (IS_ENABLED(CONFIG_APP_MBIT_RADIO_AUTOSTART)) {
		return mbit_radio_start();
	}
	return 0;
}

SYS_INIT(mbit_radio_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
