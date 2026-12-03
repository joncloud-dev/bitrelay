#include <string.h>

#include "jc_int.h"

void jc_put_u32be(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

uint32_t jc_get_u32be(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int b32val(unsigned char c)
{
	if (c >= 'A' && c <= 'Z') {
		return c - 'A';
	}
	if (c >= 'a' && c <= 'z') {
		return c - 'a';
	}
	if (c >= '2' && c <= '7') {
		return c - '2' + 26;
	}
	return -1;
}

int jc_b32_decode_nopad(const char *in, uint8_t *out, size_t out_cap, size_t *out_len)
{
	size_t n = strlen(in);
	uint32_t acc = 0;
	int bits = 0;
	size_t o = 0;

	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)in[i];
		if (c == '=') {
			break;
		}
		int v = b32val(c);
		if (v < 0) {
			return -1;
		}
		acc = (acc << 5) | (uint32_t)v;
		bits += 5;
		while (bits >= 8) {
			bits -= 8;
			if (o >= out_cap) {
				return -1;
			}
			out[o++] = (uint8_t)((acc >> bits) & 0xff);
		}
	}
	*out_len = o;
	return 0;
}