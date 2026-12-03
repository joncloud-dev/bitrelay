/* Compact SHA-256 (public-domain style) for HKDF. */

#include <string.h>

#include "jc_int.h"

static const uint32_t k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define CH(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define EP0(x) (ROR(x, 2) ^ ROR(x, 13) ^ ROR(x, 22))
#define EP1(x) (ROR(x, 6) ^ ROR(x, 11) ^ ROR(x, 25))
#define S0(x) (ROR(x, 7) ^ ROR(x, 18) ^ ((x) >> 3))
#define S1(x) (ROR(x, 17) ^ ROR(x, 19) ^ ((x) >> 10))

static void transform(uint32_t st[8], const uint8_t blk[64])
{
	uint32_t w[64];
	uint32_t a, b, c, d, e, f, g, h;

	for (int i = 0; i < 16; i++) {
		w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
		       ((uint32_t)blk[i * 4 + 2] << 8) | blk[i * 4 + 3];
	}
	for (int i = 16; i < 64; i++) {
		w[i] = S1(w[i - 2]) + w[i - 7] + S0(w[i - 15]) + w[i - 16];
	}
	a = st[0];
	b = st[1];
	c = st[2];
	d = st[3];
	e = st[4];
	f = st[5];
	g = st[6];
	h = st[7];
	for (int i = 0; i < 64; i++) {
		uint32_t t1 = h + EP1(e) + CH(e, f, g) + k[i] + w[i];
		uint32_t t2 = EP0(a) + MAJ(a, b, c);
		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}
	st[0] += a;
	st[1] += b;
	st[2] += c;
	st[3] += d;
	st[4] += e;
	st[5] += f;
	st[6] += g;
	st[7] += h;
}

typedef struct {
	uint32_t st[8];
	uint64_t len;
	uint8_t buf[64];
	size_t buf_len;
} sha256_ctx;

static void init(sha256_ctx *c)
{
	c->st[0] = 0x6a09e667;
	c->st[1] = 0xbb67ae85;
	c->st[2] = 0x3c6ef372;
	c->st[3] = 0xa54ff53a;
	c->st[4] = 0x510e527f;
	c->st[5] = 0x9b05688c;
	c->st[6] = 0x1f83d9ab;
	c->st[7] = 0x5be0cd19;
	c->len = 0;
	c->buf_len = 0;
}

static void update(sha256_ctx *c, const uint8_t *data, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		c->buf[c->buf_len++] = data[i];
		if (c->buf_len == 64) {
			transform(c->st, c->buf);
			c->len += 512;
			c->buf_len = 0;
		}
	}
}

static void final(sha256_ctx *c, uint8_t out[32])
{
	c->len += (uint64_t)c->buf_len * 8;
	c->buf[c->buf_len++] = 0x80;
	if (c->buf_len > 56) {
		while (c->buf_len < 64) {
			c->buf[c->buf_len++] = 0;
		}
		transform(c->st, c->buf);
		c->buf_len = 0;
	}
	while (c->buf_len < 56) {
		c->buf[c->buf_len++] = 0;
	}
	for (int i = 7; i >= 0; i--) {
		c->buf[c->buf_len++] = (uint8_t)(c->len >> (8 * i));
	}
	transform(c->st, c->buf);
	for (int i = 0; i < 8; i++) {
		out[i * 4] = (uint8_t)(c->st[i] >> 24);
		out[i * 4 + 1] = (uint8_t)(c->st[i] >> 16);
		out[i * 4 + 2] = (uint8_t)(c->st[i] >> 8);
		out[i * 4 + 3] = (uint8_t)c->st[i];
	}
}

int jc_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
	sha256_ctx c;

	init(&c);
	update(&c, data, len);
	final(&c, out);
	return 0;
}

static void hmac_sha256(const uint8_t *key, size_t klen, const uint8_t *msg, size_t mlen, uint8_t out[32])
{
	uint8_t kpad[64];
	uint8_t tk[32];
	const uint8_t *k = key;
	size_t kl = klen;

	memset(kpad, 0, 64);
	if (kl > 64) {
		jc_sha256(key, kl, tk);
		k = tk;
		kl = 32;
	}
	memcpy(kpad, k, kl);
	for (int i = 0; i < 64; i++) {
		kpad[i] ^= 0x36;
	}
	sha256_ctx c;
	init(&c);
	update(&c, kpad, 64);
	update(&c, msg, mlen);
	final(&c, out);
	for (int i = 0; i < 64; i++) {
		kpad[i] ^= 0x36 ^ 0x5c;
	}
	init(&c);
	update(&c, kpad, 64);
	update(&c, out, 32);
	final(&c, out);
}

int jc_hkdf_sha256(const uint8_t *secret, size_t slen, const uint8_t *salt, size_t salt_len,
		   const uint8_t *info, size_t ilen, uint8_t *out, size_t out_len)
{
	uint8_t prk[32];
	uint8_t t[32];
	uint8_t buf[256];
	size_t off = 0;
	uint8_t ctr = 1;

	uint8_t zsalt[32];
	if (salt_len == 0) {
		memset(zsalt, 0, sizeof(zsalt));
		hmac_sha256(zsalt, 32, secret, slen, prk);
	} else {
		hmac_sha256(salt, salt_len, secret, slen, prk);
	}
	while (off < out_len) {
		size_t chunk = off == 0 ? 0 : 32;
		size_t pos = 0;
		if (chunk) {
			memcpy(buf, t, 32);
			pos = 32;
		}
		if (ilen + pos + 1 > sizeof(buf)) {
			return -1;
		}
		memcpy(buf + pos, info, ilen);
		buf[pos + ilen] = ctr;
		hmac_sha256(prk, 32, buf, pos + ilen + 1, t);
		size_t copy = out_len - off;
		if (copy > 32) {
			copy = 32;
		}
		memcpy(out + off, t, copy);
		off += copy;
		ctr++;
	}
	return 0;
}