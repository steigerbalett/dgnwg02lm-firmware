/* Signature of a firmware, for the updates from GitHub. tools/signieren.py puts it behind
 * the firmware: 8 bytes "DGWSIG1" and 64 bytes ECDSA with P-256 over the SHA-256 of all
 * before. Uploads in the browser do not need it, there the password protects. */
#include <string.h>
#include <stdio.h>
#include "bearssl_hash.h"
#include "bearssl_ec.h"
#include "dgw.h"

#define SIG_LEN 64

const char *sign_text(int rc)
{
	return rc == SIGN_NONE ? "Die Firmware ist nicht unterschrieben" :
				 "Die Unterschrift der Firmware ist falsch";
}

/* read = like ota.c from the bank, 0 = worked. key = public key, 65 bytes. */
int sign_check(uint32_t len, int (*read)(uint8_t *b, uint32_t n, uint32_t at),
	       const uint8_t *key)
{
	static uint8_t buf[512];
	uint8_t hash[br_sha256_SIZE];
	br_sha256_context c;
	br_ec_public_key pk = { BR_EC_secp256r1, (unsigned char *)key, 65 };
	uint32_t at, n, end;

	if (len <= SIGN_TRAILER)
		return SIGN_NONE;
	end = len - SIGN_TRAILER;
	if (read(buf, 8, end) || memcmp(buf, "DGWSIG1", 8))
		return SIGN_NONE;
	br_sha256_init(&c);
	for (at = 0; at < end; at += n) {
		n = end - at < sizeof(buf) ? end - at : sizeof(buf);
		if (read(buf, n, at))
			return SIGN_WRONG;
		br_sha256_update(&c, buf, n);
		if (!(at & 0xfff)) {	/* the others have a turn, see ota.c */
			alive_feed();
			os_thread_sleep(os_msec_to_ticks(2));
		}
	}
	br_sha256_out(&c, hash);
	if (read(buf, SIG_LEN, end + 8))
		return SIGN_WRONG;
	return br_ecdsa_i31_vrfy_raw(&br_ec_all_m31, hash, sizeof(hash), &pk,
				     buf, SIG_LEN) ? SIGN_OK : SIGN_WRONG;
}
