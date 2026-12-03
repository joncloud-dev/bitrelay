#include <string.h>

#include "jc_int.h"

#define TAG 8
#define NONCE 13

static void cbc_mac(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *pt, size_t pt_len,
		    const uint8_t *aad, size_t aad_len, uint8_t tag[8])
{
	uint8_t mac[16];
	uint8_t b0[16];
	uint8_t l = (uint8_t)(15 - NONCE);

	memset(b0, 0, 16);
	b0[0] = (uint8_t)((l - 1) | (((TAG - 2) / 2) << 3) | (aad_len > 0 ? 0x40 : 0));
	memcpy(b0 + 1, nonce, NONCE);
	for (int i = 0; i < l; i++) {
		b0[15 - i] = (uint8_t)(pt_len >> (8 * i));
	}
	memset(mac, 0, 16);
	jc_aes_encrypt_block(key, b0, mac);

	if (aad_len > 0) {
		uint8_t enc[6 + 256];
		size_t elen = 0;
		if (aad_len < 0xff00) {
			enc[0] = (uint8_t)(aad_len >> 8);
			enc[1] = (uint8_t)aad_len;
			elen = 2;
		} else {
			enc[0] = 0xff;
			enc[1] = 0xfe;
			enc[2] = (uint8_t)(aad_len >> 24);
			enc[3] = (uint8_t)(aad_len >> 16);
			enc[4] = (uint8_t)(aad_len >> 8);
			enc[5] = (uint8_t)aad_len;
			elen = 6;
		}
		memcpy(enc + elen, aad, aad_len);
		elen += aad_len;
		while (elen % 16) {
			enc[elen++] = 0;
		}
		for (size_t i = 0; i < elen; i += 16) {
			for (int j = 0; j < 16; j++) {
				mac[j] ^= enc[i + j];
			}
			jc_aes_encrypt_block(key, mac, mac);
		}
	}
	if (pt_len > 0) {
		uint8_t blk[256];
		memcpy(blk, pt, pt_len);
		size_t plen = pt_len;
		while (plen % 16) {
			blk[plen++] = 0;
		}
		for (size_t i = 0; i < plen; i += 16) {
			for (int j = 0; j < 16; j++) {
				mac[j] ^= blk[i + j];
			}
			jc_aes_encrypt_block(key, mac, mac);
		}
	}
	memcpy(tag, mac, TAG);
}

static void ctr_xor_from_one(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *in,
			     size_t in_len, uint8_t *out)
{
	uint8_t a0[16];
	uint8_t stream[16];
	uint8_t l = (uint8_t)(15 - NONCE);
	uint32_t counter = 1;

	memset(a0, 0, 16);
	a0[0] = (uint8_t)(l - 1);
	memcpy(a0 + 1, nonce, NONCE);
	for (size_t off = 0; off < in_len; off += 16) {
		for (int i = 0; i < l; i++) {
			a0[15 - i] = (uint8_t)(counter >> (8 * i));
		}
		jc_aes_encrypt_block(key, a0, stream);
		counter++;
		size_t chunk = in_len - off;
		if (chunk > 16) {
			chunk = 16;
		}
		for (size_t i = 0; i < chunk; i++) {
			out[off + i] = in[off + i] ^ stream[i];
		}
	}
}

int jc_ccm_seal(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *pt, size_t pt_len,
		const uint8_t *aad, size_t aad_len, uint8_t *ct, size_t ct_cap, size_t *ct_len)
{
	uint8_t tag[8];
	uint8_t s0[16];

	if (ct_cap < pt_len + TAG || pt_len > 240 || aad_len > 240) {
		return -1;
	}
	cbc_mac(key, nonce, pt, pt_len, aad, aad_len, tag);
	uint8_t a0[16];
	uint8_t l = (uint8_t)(15 - NONCE);
	memset(a0, 0, 16);
	a0[0] = (uint8_t)(l - 1);
	memcpy(a0 + 1, nonce, NONCE);
	jc_aes_encrypt_block(key, a0, s0);
	ctr_xor_from_one(key, nonce, pt, pt_len, ct);
	for (int i = 0; i < TAG; i++) {
		ct[pt_len + i] = tag[i] ^ s0[i];
	}
	*ct_len = pt_len + TAG;
	return 0;
}

int jc_ccm_open(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *ct, size_t ct_len,
		const uint8_t *aad, size_t aad_len, uint8_t *pt, size_t pt_cap, size_t *pt_len)
{
	uint8_t tag[8];
	uint8_t s0[16];
	uint8_t expect[8];

	if (ct_len < TAG || pt_cap < ct_len - TAG || ct_len - TAG > 240 || aad_len > 240) {
		return -1;
	}
	size_t plen = ct_len - TAG;
	uint8_t a0[16];
	uint8_t l = (uint8_t)(15 - NONCE);
	memset(a0, 0, 16);
	a0[0] = (uint8_t)(l - 1);
	memcpy(a0 + 1, nonce, NONCE);
	jc_aes_encrypt_block(key, a0, s0);
	ctr_xor_from_one(key, nonce, ct, plen, pt);
	for (int i = 0; i < TAG; i++) {
		tag[i] = ct[plen + i] ^ s0[i];
	}
	cbc_mac(key, nonce, pt, plen, aad, aad_len, expect);
	for (int i = 0; i < TAG; i++) {
		if (tag[i] != expect[i]) {
			return -1;
		}
	}
	*pt_len = plen;
	return 0;
}