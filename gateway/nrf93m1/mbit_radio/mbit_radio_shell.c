/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/crc.h>

#include "mbit_packet.h"
#include "mbit_radio.h"

/* The serial number this gateway puts in its packets, like a micro:bit with
 * radio.setTransmitSerialNumber(true). */
static uint32_t own_serial(void)
{
	uint8_t id[16];
	ssize_t len = hwinfo_get_device_id(id, sizeof(id));

	return len > 0 ? crc32_ieee(id, len) : 0;
}

static int send_packet(const struct shell *sh, struct mbit_packet *pkt)
{
	uint8_t payload[MBIT_PAYLOAD_MAX];
	int err;

	size_t plen;

	pkt->time_ms = k_uptime_get_32();
	pkt->serial = own_serial();
	plen = mbit_packet_encode(pkt, payload);
	err = mbit_radio_send(payload, plen);
	if (err) {
		shell_error(sh, "send failed: %d", err);
	}
	return err;
}

static int parse_number(const struct shell *sh, const char *arg, double *out)
{
	char *end;

	*out = strtod(arg, &end);
	if (end == arg || *end != '\0') {
		shell_error(sh, "not a number: %s", arg);
		return -EINVAL;
	}
	return 0;
}

static int cmd_start(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	int err = mbit_radio_start();

	if (err) {
		shell_error(sh, "start failed: %d", err);
	}
	return err;
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(sh);
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	return mbit_radio_stop();
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct mbit_radio_stats s;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	mbit_radio_stats_get(&s);
	shell_print(sh, "%s, group %u, band %u (%u MHz), own serial %08x",
		    mbit_radio_is_running() ? "listening" : "stopped", mbit_radio_group(),
		    mbit_radio_band(), 2400 + mbit_radio_band(), own_serial());
	shell_print(sh, "rx %u, crc errors %u, not datagram %u, dropped %u, tx %u", s.rx_ok,
		    s.rx_crc_error, s.rx_not_datagram, s.rx_dropped, s.tx);
	return 0;
}

static int cmd_group(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);

	long g = strtol(argv[1], NULL, 0);

	if (g < 0 || g > 255) {
		shell_error(sh, "group must be 0..255");
		return -EINVAL;
	}
	return mbit_radio_set_group((uint8_t)g);
}

static int cmd_band(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);

	long b = strtol(argv[1], NULL, 0);

	if (b < 0 || b > 83) {
		shell_error(sh, "band must be 0..83");
		return -EINVAL;
	}
	return mbit_radio_set_band((uint8_t)b);
}

static int cmd_value(const struct shell *sh, size_t argc, char **argv)
{
	struct mbit_packet pkt = { .type = MBIT_PACKET_VALUE };

	ARG_UNUSED(argc);

	if (parse_number(sh, argv[2], &pkt.number)) {
		return -EINVAL;
	}
	strncpy(pkt.name, argv[1], MBIT_NAME_MAX);
	return send_packet(sh, &pkt);
}

static int cmd_number(const struct shell *sh, size_t argc, char **argv)
{
	struct mbit_packet pkt = { .type = MBIT_PACKET_NUMBER };

	ARG_UNUSED(argc);

	if (parse_number(sh, argv[1], &pkt.number)) {
		return -EINVAL;
	}
	return send_packet(sh, &pkt);
}

static int hex_val(char c)
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

static int cmd_raw_send(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t buf[MBIT_RADIO_DATAGRAM_MAX];
	size_t n = 0;

	for (size_t i = 1; i < argc && n < sizeof(buf); i++) {
		const char *p = argv[i];

		if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
			p += 2;
		}
		if (strlen(p) % 2 != 0) {
			shell_error(sh, "odd hex digit count in %s", argv[i]);
			return -EINVAL;
		}
		for (; *p && *(p + 1); p += 2) {
			int hi = hex_val(p[0]);
			int lo = hex_val(p[1]);

			if (hi < 0 || lo < 0) {
				shell_error(sh, "invalid hex");
				return -EINVAL;
			}
			buf[n++] = (uint8_t)((hi << 4) | lo);
		}
	}
	if (n == 0) {
		shell_error(sh, "need hex bytes");
		return -EINVAL;
	}
	shell_print(sh, "sending %zu B", n);
	return mbit_radio_send(buf, n);
}

static int cmd_string(const struct shell *sh, size_t argc, char **argv)
{
	struct mbit_packet pkt = { .type = MBIT_PACKET_STRING };

	ARG_UNUSED(argc);

	pkt.data_len = (uint8_t)MIN(strlen(argv[1]), MBIT_STRING_MAX);
	memcpy(pkt.data, argv[1], pkt.data_len);
	return send_packet(sh, &pkt);
}

SHELL_STATIC_SUBCMD_SET_CREATE(mbit_cmds,
	SHELL_CMD(start, NULL, "Start receiving micro:bit radio packets.", cmd_start),
	SHELL_CMD(stop, NULL, "Stop the radio.", cmd_stop),
	SHELL_CMD(status, NULL, "Show radio settings and counters.", cmd_status),
	SHELL_CMD_ARG(group, NULL, "Set the radio group: mbit group <0..255>", cmd_group, 2, 0),
	SHELL_CMD_ARG(band, NULL, "Set the frequency band: mbit band <0..83>", cmd_band, 2, 0),
	SHELL_CMD_ARG(value, NULL, "Send like radio.sendValue: mbit value <name> <number>",
		      cmd_value, 3, 0),
	SHELL_CMD_ARG(number, NULL, "Send like radio.sendNumber: mbit number <number>",
		      cmd_number, 2, 0),
	SHELL_CMD_ARG(string, NULL, "Send like radio.sendString: mbit string <text>",
		      cmd_string, 2, 0),
	SHELL_CMD_ARG(raw, NULL, "Send raw datagram payload (hex): mbit raw <hex>...",
		      cmd_raw_send, 2, 16),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mbit, &mbit_cmds, "BBC micro:bit radio", NULL);
