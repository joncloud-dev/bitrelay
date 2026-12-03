/*
 * Bitrelay micro:bit OSCORE core (portable C).
 * Compact radio frames per docs/MICROBIT-E2E.md; AES-CCM-16-64-128 + HKDF-SHA256.
 */

#ifndef JC_H_
#define JC_H_

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JC_SECRET_LEN 16
#define JC_SALT_LEN   8
#define JC_CLASS_LEN  2
#define JC_CLASS_CODE_MAX 48
#define JC_FRAME_MAX  61 /* CODAL datagram at MAXLEN 64 minus its 3-byte header */
#define JC_KID_CONTEXT_LEN 10
#define JC_PIV_MAX 5
#define JC_DOWNLINK_MAX 128
#define JC_CMD_NAME_MAX 15
#define JC_CMD_TEXT_MAX 31

/** One entry of a shadow delta: a number (bools as 0/1) or text value. */
typedef struct {
	char name[JC_CMD_NAME_MAX + 1];
	bool is_text;
	double number;
	char text[JC_CMD_TEXT_MAX + 1];
} jc_command;

/** Decoded class key material from the operator class code (base32, no padding). */
typedef struct {
	uint8_t class_id[JC_CLASS_LEN];
	uint8_t master_secret[JC_SECRET_LEN];
	uint8_t master_salt[JC_SALT_LEN];
} jc_class_keys;

/** Device-side OSCORE + radio frame state. */
typedef struct {
	uint32_t serial;
	uint32_t generation;
	uint8_t class_id[JC_CLASS_LEN];
	uint8_t id_context[JC_KID_CONTEXT_LEN];
	uint8_t kid[4];
	uint8_t sender_key[16];
	uint8_t recipient_key[16];
	uint8_t common_iv[13];
	uint64_t sender_seq;
	bool registered;   /* omit kid context on wire after first good downlink */
	bool have_keys;
} jc_ctx;

int jc_class_decode(const char *code, jc_class_keys *out);

int jc_ctx_init(jc_ctx *ctx, const jc_class_keys *keys, uint32_t serial, uint32_t generation);

/** CBOR map { name: value } with one float64 metric. */
size_t jc_cbor_metric_float(const char *name, double value, uint8_t *out, size_t cap);

/**
 * Build a request radio frame ('J') with POST /t telemetry.
 * Stores req_piv for matching the later 'K' response.
 */
int jc_uplink_frame(jc_ctx *ctx, const uint8_t *telemetry, size_t tlen,
		    uint8_t *frame, size_t frame_cap, size_t *frame_len,
		    uint8_t *req_piv, size_t *req_piv_len);

/** Build a request radio frame ('J') for POST /<path>: 't' telemetry, 's' shadow report. */
int jc_request_frame(jc_ctx *ctx, char path, const uint8_t *payload, size_t plen,
		     uint8_t *frame, size_t frame_cap, size_t *frame_len,
		     uint8_t *req_piv, size_t *req_piv_len);

/** Decrypt a downlink 'K' frame; optional envelope CBOR in downlink_out. */
int jc_downlink_frame(jc_ctx *ctx, const uint8_t *frame, size_t flen,
		      const uint8_t *req_piv, size_t req_piv_len,
		      uint8_t *downlink_out, size_t cap, size_t *out_len);

/**
 * Read the inline shadow delta from a downlink envelope
 * {1: flags, 2: {1: version, 2: diff}}. Returns 1 with *version, the raw diff map
 * and up to max decoded entries (*count) when a delta is present, 0 when none is,
 * -1 when malformed. Entries with nested or null values, or names longer than
 * JC_CMD_NAME_MAX, are skipped; longer text is truncated.
 */
int jc_envelope_commands(const uint8_t *env, size_t len, uint32_t *version,
			 const uint8_t **diff, size_t *diff_len,
			 jc_command *out, int max, int *count);

/** Shadow report {1: version, 2: reported} (reported omitted when rlen is 0). */
size_t jc_cbor_shadow_ack(uint32_t version, const uint8_t *reported, size_t rlen,
			  uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* JC_H_ */