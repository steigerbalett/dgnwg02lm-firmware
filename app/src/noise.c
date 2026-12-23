/* Noise handshake for the ESPHome protocol, see noise.h */
#include <string.h>
#include <bearssl.h>
#include "dgw.h"
#include "noise.h"

/* the state during the handshake */
struct hs {
	uint8_t h[32];		/* hash of everything so far */
	uint8_t ck[32];		/* chaining key */
	uint8_t k[32];
};

static void mix_hash(uint8_t h[32], const void *d, int len)
{
	br_sha256_context c;

	br_sha256_init(&c);
	br_sha256_update(&c, h, 32);
	br_sha256_update(&c, d, len);
	br_sha256_out(&c, h);
}

/* HKDF of Noise: ck and up to two more outputs from ck and d */
static void hkdf(uint8_t ck[32], const void *d, int len, uint8_t *o2,
		 uint8_t *o3)
{
	br_hmac_key_context kc;
	br_hmac_context c;
	uint8_t t[32], b[33];

	br_hmac_key_init(&kc, &br_sha256_vtable, ck, 32);
	br_hmac_init(&c, &kc, 0);
	br_hmac_update(&c, d, len);
	br_hmac_out(&c, t);

	br_hmac_key_init(&kc, &br_sha256_vtable, t, 32);
	b[0] = 1;
	br_hmac_init(&c, &kc, 0);
	br_hmac_update(&c, b, 1);
	br_hmac_out(&c, ck);
	memcpy(b, ck, 32);
	b[32] = 2;
	br_hmac_init(&c, &kc, 0);
	br_hmac_update(&c, b, 33);
	br_hmac_out(&c, o2);
	if (!o3)
		return;
	memcpy(b, o2, 32);
	b[32] = 3;
	br_hmac_init(&c, &kc, 0);
	br_hmac_update(&c, b, 33);
	br_hmac_out(&c, o3);
}

/* the tag is written to or compared with b + len, -1 = damaged */
static int aead(const uint8_t *key, uint32_t no, const void *ad, int adlen,
		uint8_t *b, int len, int enc)
{
	uint8_t iv[12] = { 0 }, tag[16], bad = 0;
	int i;

	for (i = 0; i < 4; i++)		/* 64 bit counter, little endian */
		iv[4 + i] = no >> (8 * i);
	br_poly1305_ctmul_run(key, iv, b, len, ad, adlen, tag,
			      br_chacha20_ct_run, enc);
	if (enc) {
		memcpy(b + len, tag, 16);
		return 0;
	}
	for (i = 0; i < 16; i++)
		bad |= tag[i] ^ b[len + i];
	return bad ? -1 : 0;
}

void noise_start(struct noise *n, const uint8_t *hello, int len)
{
	static const char name[] = NOISE_NAME;
	uint8_t pro[12 + 2 + 64];
	br_sha256_context c;

	memset(n, 0, sizeof(*n));
	br_sha256_init(&c);
	br_sha256_update(&c, name, sizeof(name) - 1);
	br_sha256_out(&c, n->tx);	/* the first chaining key */
	memcpy(n->rx, n->tx, 32);
	if (len > 64)
		len = 64;	/* then the hash is wrong and it fails later */
	memcpy(pro, "NoiseAPIInit", 12);
	pro[12] = len >> 8;
	pro[13] = len;
	memcpy(pro + 14, hello, len);
	mix_hash(n->rx, pro, 14 + len);
}

int noise_answer(struct noise *n, const uint8_t *key,
		 const uint8_t in[NOISE_MSG], uint8_t out[NOISE_MSG])
{
	const br_ec_impl *ec = &br_ec_c25519_m31;
	struct hs s;
	uint8_t t[32], e[32], dh[32], tag[16];
	int i;

	memcpy(s.h, n->rx, 32);
	memcpy(s.ck, n->tx, 32);

	/* psk, e */
	hkdf(s.ck, key, 32, t, s.k);
	mix_hash(s.h, t, 32);
	mix_hash(s.h, in, 32);
	hkdf(s.ck, in, 32, s.k, NULL);
	memcpy(tag, in + 32, 16);
	if (aead(s.k, 0, s.h, 32, tag, 0, 0) < 0)
		return -1;
	mix_hash(s.h, in + 32, 16);

	/* e, ee */
	rnd_bytes(e, 32);
	ec->mulgen(out, e, 32, BR_EC_curve25519);
	mix_hash(s.h, out, 32);
	hkdf(s.ck, out, 32, s.k, NULL);
	memcpy(dh, in, 32);
	ec->mul(dh, 32, e, 32, BR_EC_curve25519);
	for (i = 0, t[0] = 0; i < 32; i++)
		t[0] |= dh[i];
	if (!t[0])
		return -1;	/* not a real public key */
	hkdf(s.ck, dh, 32, s.k, NULL);
	aead(s.k, 0, s.h, 32, out + 32, 0, 1);

	hkdf(s.ck, "", 0, n->tx, NULL);
	memcpy(n->rx, s.ck, 32);
	n->nrx = n->ntx = 0;
	memset(e, 0, sizeof(e));
	memset(&s, 0, sizeof(s));
	return 0;
}

void noise_encrypt(struct noise *n, uint8_t *b, int len)
{
	aead(n->tx, n->ntx++, NULL, 0, b, len, 1);
}

int noise_decrypt(struct noise *n, uint8_t *b, int len)
{
	len -= NOISE_TAG;
	if (len < 0 || aead(n->rx, n->nrx++, NULL, 0, b, len, 0) < 0)
		return -1;
	return len;
}
