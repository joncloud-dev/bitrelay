#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jc.h"

/*
 * host_test            self-check
 * host_test uplink [seq]   print "<frame hex> <piv hex>" for temp=21.5
 * host_test downlink <frame hex> <piv hex>   print decrypted payload hex
 * host_test commands <envelope hex>   print "v <version>" then "<name> n|s <value>" lines
 * host_test ack <seq> <envelope hex>   print "<frame hex> <piv hex>" for the POST /s ack
 */

static void put_hex(const uint8_t *b, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		printf("%02x", b[i]);
	}
}

static int get_hex(const char *s, uint8_t *out, size_t cap, size_t *n)
{
	size_t l = strlen(s);

	if (l % 2 || l / 2 > cap) {
		return -1;
	}
	for (size_t i = 0; i < l / 2; i++) {
		unsigned v;
		if (sscanf(s + 2 * i, "%2x", &v) != 1) {
			return -1;
		}
		out[i] = (uint8_t)v;
	}
	*n = l / 2;
	return 0;
}

static int setup(jc_ctx *ctx)
{
	jc_class_keys keys;

	memcpy(keys.class_id, "\xab\xcd", 2);
	memcpy(keys.master_secret,
	       "\x6b\xd0\x8c\x46\x3c\x8a\x12\x21\x4d\x3a\x57\x58\x7f\x4e\x77\xf1", 16);
	memcpy(keys.master_salt, "\x73\xf8\xbf\x62\xa6\x04\x6a\xe5", 8);
	return jc_ctx_init(ctx, &keys, 0x12345678, 1);
}

int main(int argc, char **argv)
{
	jc_ctx ctx;
	uint8_t telem[32];
	size_t tlen;
	uint8_t frame[JC_FRAME_MAX];
	size_t flen;
	uint8_t piv[JC_PIV_MAX];
	size_t piv_len;

	if (setup(&ctx) != 0) {
		fprintf(stderr, "ctx init failed\n");
		return 1;
	}

	if (argc == 4 && strcmp(argv[1], "downlink") == 0) {
		uint8_t out[JC_DOWNLINK_MAX];
		size_t out_len;

		if (get_hex(argv[2], frame, sizeof(frame), &flen) ||
		    get_hex(argv[3], piv, sizeof(piv), &piv_len)) {
			fprintf(stderr, "bad hex\n");
			return 1;
		}
		if (jc_downlink_frame(&ctx, frame, flen, piv, piv_len, out, sizeof(out),
				      &out_len) != 0) {
			fprintf(stderr, "downlink rejected\n");
			return 1;
		}
		put_hex(out, out_len);
		printf("\n");
		return 0;
	}

	if ((argc == 3 && strcmp(argv[1], "commands") == 0) ||
	    (argc == 4 && strcmp(argv[1], "ack") == 0)) {
		uint8_t env[JC_DOWNLINK_MAX], ack[JC_DOWNLINK_MAX];
		size_t env_len, diff_len, ack_len;
		const uint8_t *diff;
		uint32_t version;
		jc_command cmds[8];
		int count;

		if (get_hex(argv[argc - 1], env, sizeof(env), &env_len)) {
			fprintf(stderr, "bad hex\n");
			return 1;
		}
		if (jc_envelope_commands(env, env_len, &version, &diff, &diff_len, cmds, 8, &count) != 1) {
			fprintf(stderr, "no delta\n");
			return 1;
		}
		if (argv[1][0] == 'c') {
			printf("v %u\n", (unsigned)version);
			for (int i = 0; i < count; i++) {
				if (cmds[i].is_text) {
					printf("%s s %s\n", cmds[i].name, cmds[i].text);
				} else {
					printf("%s n %g\n", cmds[i].name, cmds[i].number);
				}
			}
			return 0;
		}
		ctx.sender_seq = strtoull(argv[2], NULL, 10);
		ack_len = jc_cbor_shadow_ack(version, diff, diff_len, ack, sizeof(ack));
		if (ack_len == 0 ||
		    jc_request_frame(&ctx, 's', ack, ack_len, frame, sizeof(frame), &flen, piv, &piv_len) != 0) {
			fprintf(stderr, "ack frame failed\n");
			return 1;
		}
		put_hex(frame, flen);
		printf(" ");
		put_hex(piv, piv_len);
		printf("\n");
		return 0;
	}

	if (argc == 3 && strcmp(argv[1], "uplink") == 0) {
		ctx.sender_seq = strtoull(argv[2], NULL, 10);
	}
	tlen = jc_cbor_metric_float("temp", 21.5, telem, sizeof(telem));
	if (tlen == 0) {
		fprintf(stderr, "cbor metric failed\n");
		return 1;
	}
	if (jc_uplink_frame(&ctx, telem, tlen, frame, sizeof(frame), &flen, piv, &piv_len) != 0) {
		fprintf(stderr, "uplink frame failed\n");
		return 1;
	}
	if (flen < 10 || frame[0] != 'J' || flen > JC_FRAME_MAX) {
		fprintf(stderr, "bad frame\n");
		return 1;
	}

	if (argc >= 2 && strcmp(argv[1], "uplink") == 0) {
		put_hex(frame, flen);
		printf(" ");
		put_hex(piv, piv_len);
		printf("\n");
		return 0;
	}

	printf("ok uplink %zu B piv %zu\n", flen, piv_len);

	/* {1: 1, 2: {1: 7, 2: {"led": "on", "speed": 3, "neg": -2, "f": 1.5, "on": true, "n": null}}} */
	static const uint8_t env[] = {
		0xa2, 0x01, 0x01, 0x02, 0xa2, 0x01, 0x07, 0x02, 0xa6,
		0x63, 'l', 'e', 'd', 0x62, 'o', 'n',
		0x65, 's', 'p', 'e', 'e', 'd', 0x03,
		0x63, 'n', 'e', 'g', 0x21,
		0x61, 'f', 0xf9, 0x3e, 0x00,
		0x62, 'o', 'n', 0xf5,
		0x61, 'n', 0xf6,
	};
	const uint8_t *diff;
	size_t diff_len;
	uint32_t version;
	jc_command cmds[8];
	int count;

	if (jc_envelope_commands(env, sizeof(env), &version, &diff, &diff_len, cmds, 8, &count) != 1 ||
	    version != 7 || count != 5 || diff != env + 8 || diff_len != sizeof(env) - 8 ||
	    strcmp(cmds[0].name, "led") || !cmds[0].is_text || strcmp(cmds[0].text, "on") ||
	    cmds[1].number != 3 || cmds[2].number != -2 || cmds[3].number != 1.5 ||
	    strcmp(cmds[4].name, "on") || cmds[4].number != 1) {
		fprintf(stderr, "envelope commands failed\n");
		return 1;
	}
	printf("ok commands %d\n", count);
	if (jc_envelope_commands(env, 3, &version, &diff, &diff_len, cmds, 8, &count) != -1 ||
	    jc_envelope_commands((const uint8_t *)"\xa1\x01\x01", 3, &version, &diff, &diff_len,
				 cmds, 8, &count) != 0) {
		fprintf(stderr, "envelope edge cases failed\n");
		return 1;
	}
	return 0;
}
