#include <string.h>

#include "jc.h"
#include "jc_int.h"

int jc_class_decode(const char *code, jc_class_keys *out)
{
	uint8_t raw[32];
	size_t n = 0;

	if (code == NULL || out == NULL) {
		return -1;
	}
	if (jc_b32_decode_nopad(code, raw, sizeof(raw), &n) != 0) {
		return -1;
	}
	if (n != JC_CLASS_LEN + JC_SECRET_LEN + JC_SALT_LEN) {
		return -1;
	}
	memcpy(out->class_id, raw, JC_CLASS_LEN);
	memcpy(out->master_secret, raw + JC_CLASS_LEN, JC_SECRET_LEN);
	memcpy(out->master_salt, raw + JC_CLASS_LEN + JC_SECRET_LEN, JC_SALT_LEN);
	return 0;
}