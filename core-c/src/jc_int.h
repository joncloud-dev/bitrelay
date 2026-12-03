#ifndef JC_INT_H_
#define JC_INT_H_

#include <stddef.h>
#include <stdint.h>

#define JC_AEAD_ALG 10
#define JC_AEAD_TAG 8
#define JC_AEAD_NONCE 13
#define JC_OSCORE_OPT 9

void jc_put_u32be(uint8_t *p, uint32_t v);
uint32_t jc_get_u32be(const uint8_t *p);
int jc_b32_decode_nopad(const char *in, uint8_t *out, size_t out_cap, size_t *out_len);

size_t jc_cbor_uint(uint64_t n, uint8_t *out, size_t cap);
size_t jc_cbor_bytes(const uint8_t *b, size_t len, uint8_t *out, size_t cap);
size_t jc_cbor_text(const char *t, uint8_t *out, size_t cap);
size_t jc_cbor_float64(double v, uint8_t *out, size_t cap);
size_t jc_cbor_array(size_t n, uint8_t *out, size_t cap);
size_t jc_cbor_map(size_t n, uint8_t *out, size_t cap);
size_t jc_cbor_null(uint8_t *out, size_t cap);

int jc_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
int jc_hkdf_sha256(const uint8_t *secret, size_t slen, const uint8_t *salt, size_t salt_len,
		   const uint8_t *info, size_t ilen, uint8_t *out, size_t out_len);

void jc_aes_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);

int jc_ccm_seal(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *pt, size_t pt_len,
		const uint8_t *aad, size_t aad_len, uint8_t *ct, size_t ct_cap, size_t *ct_len);
int jc_ccm_open(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *ct, size_t ct_len,
		const uint8_t *aad, size_t aad_len, uint8_t *pt, size_t pt_cap, size_t *pt_len);

int jc_oscore_derive(const uint8_t secret[16], const uint8_t salt[8], const uint8_t *id_ctx,
		     size_t id_ctx_len, const uint8_t *sender_id, size_t sid_len,
		     const uint8_t *recipient_id, size_t rid_len, uint8_t sender_key[16],
		     uint8_t recipient_key[16], uint8_t common_iv[13]);

void jc_oscore_nonce(const uint8_t common_iv[13], const uint8_t *id_piv, size_t id_len,
		     const uint8_t *piv, size_t piv_len, uint8_t nonce[13]);

size_t jc_oscore_enc_aad(const uint8_t *kid, size_t kid_len, const uint8_t *piv, size_t piv_len,
			 uint8_t *out, size_t cap);

size_t jc_coap_post_plaintext(char path, const uint8_t *payload, size_t plen, uint8_t *out, size_t cap);
size_t jc_encode_oscore_opt(const uint8_t *piv, size_t piv_len, const uint8_t *kid, size_t kid_len,
			    const uint8_t *kid_ctx, size_t kc_len, uint8_t *out, size_t cap);

#endif