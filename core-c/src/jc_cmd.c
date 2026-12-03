#include <math.h>
#include <string.h>

#include "jc.h"
#include "jc_int.h"

typedef struct {
	const uint8_t *p;
	size_t len;
	size_t pos;
} rd_t;

/* Definite-length heads only; for major 7, *arg holds the float bits. */
static int head(rd_t *r, uint8_t *major, uint8_t *ai, uint64_t *arg)
{
	size_t n;

	if (r->pos >= r->len) {
		return -1;
	}
	*major = r->p[r->pos] >> 5;
	*ai = r->p[r->pos] & 0x1f;
	r->pos++;
	if (*ai < 24) {
		*arg = *ai;
		return 0;
	}
	if (*ai > 27) {
		return -1;
	}
	n = (size_t)1 << (*ai - 24);
	if (r->len - r->pos < n) {
		return -1;
	}
	*arg = 0;
	for (size_t i = 0; i < n; i++) {
		*arg = (*arg << 8) | r->p[r->pos++];
	}
	return 0;
}

static int skip(rd_t *r, int depth)
{
	uint8_t major, ai;
	uint64_t arg;

	if (depth > 4 || head(r, &major, &ai, &arg) != 0) {
		return -1;
	}
	switch (major) {
	case 2:
	case 3:
		if (arg > r->len - r->pos) {
			return -1;
		}
		r->pos += (size_t)arg;
		return 0;
	case 4:
	case 5:
		if (arg > r->len) {
			return -1;
		}
		for (uint64_t i = 0; i < (major == 5 ? 2 * arg : arg); i++) {
			if (skip(r, depth + 1) != 0) {
				return -1;
			}
		}
		return 0;
	case 6:
		return skip(r, depth + 1);
	default:
		return 0;
	}
}

static double half_to_double(uint16_t h)
{
	int e = (h >> 10) & 0x1f;
	int m = h & 0x3ff;
	double v;

	if (e == 0) {
		v = ldexp(m, -24);
	} else if (e == 31) {
		v = m ? NAN : INFINITY;
	} else {
		v = ldexp(m + 1024, e - 25);
	}
	return (h & 0x8000) ? -v : v;
}

/* 1 when c holds a value, 0 when the value was skipped, -1 when malformed. */
static int read_value(rd_t *r, jc_command *c)
{
	size_t start = r->pos;
	uint8_t major, ai;
	uint64_t arg;

	if (head(r, &major, &ai, &arg) != 0) {
		return -1;
	}
	switch (major) {
	case 0:
		c->number = (double)arg;
		return 1;
	case 1:
		c->number = -1.0 - (double)arg;
		return 1;
	case 3: {
		if (arg > r->len - r->pos) {
			return -1;
		}
		size_t n = arg > JC_CMD_TEXT_MAX ? JC_CMD_TEXT_MAX : (size_t)arg;
		memcpy(c->text, r->p + r->pos, n);
		c->text[n] = 0;
		c->is_text = true;
		r->pos += (size_t)arg;
		return 1;
	}
	case 7:
		if (ai == 20 || ai == 21) {
			c->number = ai == 21;
			return 1;
		}
		if (ai == 25) {
			c->number = half_to_double((uint16_t)arg);
			return 1;
		}
		if (ai == 26) {
			uint32_t bits = (uint32_t)arg;
			float f;
			memcpy(&f, &bits, sizeof(f));
			c->number = f;
			return 1;
		}
		if (ai == 27) {
			memcpy(&c->number, &arg, sizeof(c->number));
			return 1;
		}
		return 0;
	default:
		r->pos = start;
		return skip(r, 0) == 0 ? 0 : -1;
	}
}

/* Finds uint key k in the map at r; *val spans its value. 1 found, 0 absent, -1 malformed. */
static int map_find(rd_t r, uint64_t k, rd_t *val)
{
	uint8_t major, ai;
	uint64_t n;
	int found = 0;

	if (head(&r, &major, &ai, &n) != 0 || major != 5 || n > r.len) {
		return -1;
	}
	for (uint64_t i = 0; i < n; i++) {
		size_t kpos = r.pos;
		uint64_t key;

		if (head(&r, &major, &ai, &key) != 0) {
			return -1;
		}
		if (major != 0) {
			r.pos = kpos;
			if (skip(&r, 0) != 0) {
				return -1;
			}
		}
		size_t vpos = r.pos;
		if (skip(&r, 0) != 0) {
			return -1;
		}
		if (major == 0 && key == k) {
			val->p = r.p + vpos;
			val->len = r.pos - vpos;
			val->pos = 0;
			found = 1;
		}
	}
	return found;
}

int jc_envelope_commands(const uint8_t *env, size_t len, uint32_t *version,
			 const uint8_t **diff, size_t *diff_len,
			 jc_command *out, int max, int *count)
{
	rd_t r = {env, len, 0}, delta, ver, dm;
	uint8_t major, ai;
	uint64_t v, n;
	int rc;

	*count = 0;
	if (len == 0) {
		return 0;
	}
	rc = map_find(r, 2, &delta);
	if (rc <= 0) {
		return rc;
	}
	if (map_find(delta, 1, &ver) != 1 || map_find(delta, 2, &dm) != 1) {
		return -1;
	}
	if (head(&ver, &major, &ai, &v) != 0 || major != 0 || v > UINT32_MAX) {
		return -1;
	}
	*version = (uint32_t)v;
	*diff = dm.p;
	*diff_len = dm.len;

	if (head(&dm, &major, &ai, &n) != 0 || major != 5 || n > dm.len) {
		return -1;
	}
	for (uint64_t i = 0; i < n; i++) {
		jc_command c;
		size_t kpos = dm.pos;
		uint64_t klen;

		memset(&c, 0, sizeof(c));
		if (head(&dm, &major, &ai, &klen) != 0) {
			return -1;
		}
		if (major != 3 || klen > JC_CMD_NAME_MAX || klen > dm.len - dm.pos) {
			dm.pos = kpos;
			if (skip(&dm, 0) != 0 || skip(&dm, 0) != 0) {
				return -1;
			}
			continue;
		}
		memcpy(c.name, dm.p + dm.pos, (size_t)klen);
		dm.pos += (size_t)klen;
		rc = read_value(&dm, &c);
		if (rc < 0) {
			return -1;
		}
		if (rc > 0 && *count < max) {
			out[(*count)++] = c;
		}
	}
	return 1;
}

size_t jc_cbor_shadow_ack(uint32_t version, const uint8_t *reported, size_t rlen,
			  uint8_t *out, size_t cap)
{
	size_t off, w;

	off = jc_cbor_map(rlen ? 2 : 1, out, cap);
	if (off == 0 || (w = jc_cbor_uint(1, out + off, cap - off)) == 0) {
		return 0;
	}
	off += w;
	if ((w = jc_cbor_uint(version, out + off, cap - off)) == 0) {
		return 0;
	}
	off += w;
	if (rlen) {
		if ((w = jc_cbor_uint(2, out + off, cap - off)) == 0 || cap - off - w < rlen) {
			return 0;
		}
		off += w;
		memcpy(out + off, reported, rlen);
		off += rlen;
	}
	return off;
}
