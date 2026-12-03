#include <math.h>
#include <string.h>

#include "jc.h"
#include "jc_int.h"

size_t jc_cbor_uint(uint64_t n, uint8_t *out, size_t cap)
{
	if (cap < 1) {
		return 0;
	}
	if (n < 24) {
		out[0] = (uint8_t)n;
		return 1;
	}
	if (n < (1ULL << 8) && cap >= 2) {
		out[0] = 24;
		out[1] = (uint8_t)n;
		return 2;
	}
	if (n < (1ULL << 16) && cap >= 3) {
		out[0] = 25;
		out[1] = (uint8_t)(n >> 8);
		out[2] = (uint8_t)n;
		return 3;
	}
	if (n < (1ULL << 32) && cap >= 5) {
		out[0] = 26;
		out[1] = (uint8_t)(n >> 24);
		out[2] = (uint8_t)(n >> 16);
		out[3] = (uint8_t)(n >> 8);
		out[4] = (uint8_t)n;
		return 5;
	}
	return 0;
}

size_t jc_cbor_text(const char *t, uint8_t *out, size_t cap)
{
	size_t n = strlen(t);
	size_t h;

	if (n < 24) {
		h = jc_cbor_uint(n, out, cap);
		if (h == 0) {
			return 0;
		}
		out[0] |= 0x60;
	} else if (n < 256 && cap >= 2 + n) {
		out[0] = 0x78;
		out[1] = (uint8_t)n;
		h = 2;
	} else {
		return 0;
	}
	if (h + n > cap) {
		return 0;
	}
	memcpy(out + h, t, n);
	return h + n;
}

size_t jc_cbor_bytes(const uint8_t *b, size_t len, uint8_t *out, size_t cap)
{
	size_t h = jc_cbor_uint(len, out, cap);

	if (h == 0 || h + len > cap) {
		return 0;
	}
	out[0] |= 0x40;
	memcpy(out + h, b, len);
	return h + len;
}

size_t jc_cbor_array(size_t n, uint8_t *out, size_t cap)
{
	if (n < 24 && cap >= 1) {
		out[0] = (uint8_t)(0x80 | n);
		return 1;
	}
	return 0;
}

size_t jc_cbor_map(size_t n, uint8_t *out, size_t cap)
{
	if (n < 24 && cap >= 1) {
		out[0] = (uint8_t)(0xa0 | n);
		return 1;
	}
	return 0;
}

size_t jc_cbor_null(uint8_t *out, size_t cap)
{
	if (cap < 1) {
		return 0;
	}
	out[0] = 0xf6;
	return 1;
}

size_t jc_cbor_float64(double v, uint8_t *out, size_t cap)
{
	uint64_t bits;
	if (cap < 9) {
		return 0;
	}
	out[0] = 0xfb;
	memcpy(&bits, &v, 8);
	/* big-endian float bits */
	for (int i = 0; i < 8; i++) {
		out[1 + i] = (uint8_t)(bits >> (56 - 8 * i));
	}
	return 9;
}

size_t jc_cbor_metric_float(const char *name, double value, uint8_t *out, size_t cap)
{
	size_t off = 0, w;

	w = jc_cbor_map(1, out + off, cap - off);
	off += w;
	w = jc_cbor_text(name, out + off, cap - off);
	off += w;
	w = jc_cbor_float64(value, out + off, cap - off);
	off += w;
	return (w == 0 || off > cap) ? 0 : off;
}