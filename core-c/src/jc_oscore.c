#include <string.h>

#include "jc.h"
#include "jc_int.h"

static size_t build_info(const uint8_t *id, size_t id_len, const uint8_t *id_ctx, size_t ic_len, const char *typ,
			 int length, uint8_t *out, size_t cap)
{
	size_t off = 0;
	uint8_t tmp[96];

	if (jc_cbor_array(5, out, cap) == 0) {
		return 0;
	}
	off = 1;
	off += jc_cbor_bytes(id, id_len, out + off, cap - off);
	if (id_ctx == NULL || ic_len == 0) {
		off += jc_cbor_null(out + off, cap - off);
	} else {
		off += jc_cbor_bytes(id_ctx, ic_len, out + off, cap - off);
	}
	off += jc_cbor_uint(JC_AEAD_ALG, out + off, cap - off);
	off += jc_cbor_text(typ, out + off, cap - off);
	off += jc_cbor_uint((uint64_t)length, out + off, cap - off);
	(void)tmp;
	return off;
}

int jc_oscore_derive(const uint8_t secret[16], const uint8_t salt[8], const uint8_t *id_ctx,
		     size_t id_ctx_len, const uint8_t *sender_id, size_t sid_len,
		     const uint8_t *recipient_id, size_t rid_len, uint8_t sender_key[16],
		     uint8_t recipient_key[16], uint8_t common_iv[13])
{
	uint8_t info[96];
	size_t n;

	n = build_info(sender_id, sid_len, id_ctx, id_ctx_len, "Key", 16, info, sizeof(info));
	if (n == 0 || jc_hkdf_sha256(secret, 16, salt, 8, info, n, sender_key, 16) != 0) {
		return -1;
	}
	n = build_info(recipient_id, rid_len, id_ctx, id_ctx_len, "Key", 16, info, sizeof(info));
	if (n == 0 || jc_hkdf_sha256(secret, 16, salt, 8, info, n, recipient_key, 16) != 0) {
		return -1;
	}
	n = build_info((const uint8_t *)"", 0, id_ctx, id_ctx_len, "IV", 13, info, sizeof(info));
	if (n == 0 || jc_hkdf_sha256(secret, 16, salt, 8, info, n, common_iv, 13) != 0) {
		return -1;
	}
	return 0;
}

void jc_oscore_nonce(const uint8_t common_iv[13], const uint8_t *id_piv, size_t id_len,
		     const uint8_t *piv, size_t piv_len, uint8_t nonce[13])
{
	uint8_t partial[13];

	memset(partial, 0, 13);
	partial[0] = (uint8_t)id_len;
	size_t id_region = 13 - 6;
	if (id_len > id_region) {
		id_len = id_region;
	}
	memcpy(partial + 1 + id_region - id_len, id_piv, id_len);
	memcpy(partial + 13 - piv_len, piv, piv_len);
	for (int i = 0; i < 13; i++) {
		nonce[i] = partial[i] ^ common_iv[i];
	}
}

size_t jc_oscore_enc_aad(const uint8_t *kid, size_t kid_len, const uint8_t *piv, size_t piv_len,
			 uint8_t *out, size_t cap)
{
	uint8_t e2[128];
	size_t eoff = 0;
	size_t off = 0;

	eoff += jc_cbor_array(5, e2, sizeof(e2));
	eoff += jc_cbor_uint(1, e2 + eoff, sizeof(e2) - eoff);
	e2[eoff] = 0x81;
	eoff += 1;
	eoff += jc_cbor_uint(JC_AEAD_ALG, e2 + eoff, sizeof(e2) - eoff);
	eoff += jc_cbor_bytes(kid, kid_len, e2 + eoff, sizeof(e2) - eoff);
	eoff += jc_cbor_bytes(piv, piv_len, e2 + eoff, sizeof(e2) - eoff);
	eoff += jc_cbor_bytes((const uint8_t *)"", 0, e2 + eoff, sizeof(e2) - eoff);

	if (jc_cbor_array(3, out, cap) == 0) {
		return 0;
	}
	off = 1;
	off += jc_cbor_text("Encrypt0", out + off, cap - off);
	off += jc_cbor_bytes((const uint8_t *)"", 0, out + off, cap - off);
	off += jc_cbor_bytes(e2, eoff, out + off, cap - off);
	return off;
}

static size_t encode_piv(uint64_t seq, uint8_t *piv, size_t cap)
{
	uint8_t be[8];
	size_t i;
	size_t n;

	for (i = 0; i < 8; i++) {
		be[i] = (uint8_t)(seq >> (56 - 8 * i));
	}
	i = 0;
	while (i < 7 && be[i] == 0) {
		i++;
	}
	n = 8 - i;
	if (n > cap) {
		return 0;
	}
	memcpy(piv, be + i, n);
	return n;
}

size_t jc_coap_post_plaintext(char path, const uint8_t *payload, size_t plen, uint8_t *out, size_t cap)
{
	uint8_t opts[16];
	size_t olen = 0;

	/* Uri-Path: delta 11, len 1 */
	opts[olen++] = 0xb1;
	opts[olen++] = (uint8_t)path;
	/* Content-Format 60: delta 1 (12-11), len 1 */
	opts[olen++] = 0x11;
	opts[olen++] = 60;
	if (cap < 1 + olen + 1 + plen) {
		return 0;
	}
	out[0] = 0x02; /* POST */
	memcpy(out + 1, opts, olen);
	out[1 + olen] = 0xff;
	memcpy(out + 2 + olen, payload, plen);
	return 2 + olen + plen;
}

size_t jc_encode_oscore_opt(const uint8_t *piv, size_t piv_len, const uint8_t *kid, size_t kid_len,
			    const uint8_t *kid_ctx, size_t kc_len, uint8_t *out, size_t cap)
{
	size_t need = 1 + piv_len + (kid_ctx ? 1 + kc_len : 0) + kid_len;
	if (cap < need || piv_len > 5) {
		return 0;
	}
	uint8_t flag = (uint8_t)(piv_len & 0x07);
	if (kid_ctx && kc_len) {
		flag |= 0x10;
	}
	if (kid_len) {
		flag |= 0x08;
	}
	size_t off = 0;
	out[off++] = flag;
	memcpy(out + off, piv, piv_len);
	off += piv_len;
	if (kid_ctx && kc_len) {
		out[off++] = (uint8_t)kc_len;
		memcpy(out + off, kid_ctx, kc_len);
		off += kc_len;
	}
	if (kid_len) {
		memcpy(out + off, kid, kid_len);
		off += kid_len;
	}
	return off;
}

int jc_ctx_init(jc_ctx *ctx, const jc_class_keys *keys, uint32_t serial, uint32_t generation)
{
	if (ctx == NULL || keys == NULL) {
		return -1;
	}
	memset(ctx, 0, sizeof(*ctx));
	ctx->serial = serial;
	ctx->generation = generation;
	memcpy(ctx->class_id, keys->class_id, 2);
	ctx->id_context[0] = keys->class_id[0];
	ctx->id_context[1] = keys->class_id[1];
	jc_put_u32be(ctx->id_context + 2, serial);
	jc_put_u32be(ctx->id_context + 6, generation);
	jc_put_u32be(ctx->kid, serial);
	if (jc_oscore_derive(keys->master_secret, keys->master_salt, ctx->id_context, JC_KID_CONTEXT_LEN,
			     ctx->kid, 4, (const uint8_t *)"\x01", 1, ctx->sender_key,
			     ctx->recipient_key, ctx->common_iv) != 0) {
		return -1;
	}
	ctx->have_keys = true;
	return 0;
}

int jc_uplink_frame(jc_ctx *ctx, const uint8_t *telemetry, size_t tlen, uint8_t *frame,
		    size_t frame_cap, size_t *frame_len, uint8_t *req_piv, size_t *req_piv_len)
{
	return jc_request_frame(ctx, 't', telemetry, tlen, frame, frame_cap, frame_len, req_piv,
				req_piv_len);
}

int jc_request_frame(jc_ctx *ctx, char path, const uint8_t *payload, size_t plen_in,
		     uint8_t *frame, size_t frame_cap, size_t *frame_len, uint8_t *req_piv,
		     size_t *req_piv_len)
{
	uint8_t plain[96];
	uint8_t aad[160];
	uint8_t ct[96];
	uint8_t piv[JC_PIV_MAX];
	size_t plen, alen, piv_len, ct_len;
	size_t off = 0;
	uint8_t opt[32];
	size_t olen;

	if (!ctx || !ctx->have_keys) {
		return -1;
	}
	plen = jc_coap_post_plaintext(path, payload, plen_in, plain, sizeof(plain));
	if (plen == 0) {
		return -1;
	}
	piv_len = encode_piv(ctx->sender_seq, piv, sizeof(piv));
	if (piv_len == 0) {
		return -1;
	}
	alen = jc_oscore_enc_aad(ctx->kid, 4, piv, piv_len, aad, sizeof(aad));
	if (alen == 0) {
		return -1;
	}
	uint8_t nonce[13];
	jc_oscore_nonce(ctx->common_iv, ctx->kid, 4, piv, piv_len, nonce);
	if (jc_ccm_seal(ctx->sender_key, nonce, plain, plen, aad, alen, ct, sizeof(ct), &ct_len) != 0) {
		return -1;
	}
	uint8_t flags = ctx->registered ? 0 : 1;
	uint64_t piv_u = 0;
	uint8_t piv_cbor_buf[9];
	for (size_t i = 0; i < piv_len; i++) {
		piv_u = (piv_u << 8) | piv[i];
	}
	size_t piv_cbor = jc_cbor_uint(piv_u, piv_cbor_buf, sizeof(piv_cbor_buf));
	if (piv_cbor == 0) {
		return -1;
	}
	if (frame_cap < 1 + 1 + 4 + (flags ? 6 : 0) + piv_cbor + ct_len) {
		return -1;
	}
	ctx->sender_seq++;
	frame[off++] = 'J';
	frame[off++] = flags;
	jc_put_u32be(frame + off, ctx->serial);
	off += 4;
	if (flags) {
		frame[off++] = ctx->class_id[0];
		frame[off++] = ctx->class_id[1];
		jc_put_u32be(frame + off, ctx->generation);
		off += 4;
	}
	memcpy(frame + off, piv_cbor_buf, piv_cbor);
	off += piv_cbor;
	memcpy(frame + off, ct, ct_len);
	off += ct_len;
	*frame_len = off;
	memcpy(req_piv, piv, piv_len);
	*req_piv_len = piv_len;
	(void)olen;
	(void)opt;
	return 0;
}

int jc_downlink_frame(jc_ctx *ctx, const uint8_t *frame, size_t flen, const uint8_t *req_piv,
		      size_t req_piv_len, uint8_t *downlink_out, size_t cap, size_t *out_len)
{
	uint8_t plain[128];
	uint8_t aad[160];
	uint8_t nonce[13];
	size_t off = 1;
	uint32_t serial;
	size_t alen, pt_len;

	if (flen < 6 || frame[0] != 'K') {
		return -1;
	}
	serial = jc_get_u32be(frame + 1);
	off = 5;
	if (serial != ctx->serial) {
		return -1;
	}
	if (off + req_piv_len > flen) {
		return -1;
	}
	if (memcmp(frame + off, req_piv, req_piv_len) != 0) {
		return -1;
	}
	off += req_piv_len;
	size_t ct_len = flen - off;
	alen = jc_oscore_enc_aad(ctx->kid, 4, req_piv, req_piv_len, aad, sizeof(aad));
	jc_oscore_nonce(ctx->common_iv, ctx->kid, 4, req_piv, req_piv_len, nonce);
	if (jc_ccm_open(ctx->recipient_key, nonce, frame + off, ct_len, aad, alen, plain,
			sizeof(plain), &pt_len) != 0) {
		return -1;
	}
	/* plaintext: code || options || 0xff || payload */
	size_t p = 0;
	if (pt_len < 2 || plain[p++] != 0x44) {
		return -1;
	}
	while (p < pt_len && plain[p] != 0xff) {
		uint8_t d = plain[p] >> 4;
		size_t l = plain[p] & 0x0f;
		p++;
		if (d == 15 || l == 15) {
			return -1;
		}
		p += (d == 13) ? 1 : (d == 14) ? 2 : 0;
		if (l == 13) {
			if (p >= pt_len) {
				return -1;
			}
			l = 13 + plain[p++];
		} else if (l == 14) {
			return -1;
		}
		p += l;
	}
	if (p > pt_len) {
		return -1;
	}
	if (p < pt_len) {
		p++;
	}
	size_t pay = pt_len - p;
	if (pay > cap) {
		return -1;
	}
	memcpy(downlink_out, plain + p, pay);
	*out_len = pay;
	ctx->registered = true;
	return 0;
}