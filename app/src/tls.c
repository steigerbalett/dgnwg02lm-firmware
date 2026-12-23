/* TLS 1.2 client on top of BearSSL, see tls.h.
 *
 * Home Assistant accepts ECDHE with AES-GCM or ChaCha20-Poly1305.
 */
#include <string.h>
#include <lwip/sockets.h>
#include <bearssl.h>
#include "dgw.h"
#include "tls.h"

/* takes the key out of the first certificate and trusts it */
struct any_cert {
	const br_x509_class *vtable;
	br_x509_decoder_context dc;
	int no;
};

struct tls {
	br_ssl_client_context cc;
	struct any_cert x;
	br_sslio_context io;
	tls_io rd, wr;
	uint8_t buf[BR_SSL_BUFSIZE_MONO];
};

static void x_start_chain(const br_x509_class **c, const char *name)
{
	((struct any_cert *)c)->no = 0;
}

static void x_start_cert(const br_x509_class **c, uint32_t len)
{
	struct any_cert *x = (struct any_cert *)c;

	if (x->no == 0)
		br_x509_decoder_init(&x->dc, NULL, NULL, NULL, NULL);
}

static void x_append(const br_x509_class **c, const unsigned char *b, size_t n)
{
	struct any_cert *x = (struct any_cert *)c;

	if (x->no == 0)
		br_x509_decoder_push(&x->dc, b, n);
}

static void x_end_cert(const br_x509_class **c)
{
	((struct any_cert *)c)->no++;
}

static unsigned x_end_chain(const br_x509_class **c)
{
	struct any_cert *x = (struct any_cert *)c;

	return x->no ? br_x509_decoder_last_error(&x->dc) :
		       BR_ERR_X509_EMPTY_CHAIN;
}

static const br_x509_pkey *x_get_pkey(const br_x509_class *const *c,
				      unsigned *usages)
{
	struct any_cert *x = (struct any_cert *)c;

	if (usages)
		*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
	return br_x509_decoder_get_pkey(&x->dc);
}

static const br_x509_class any_cert_vtable = {
	sizeof(struct any_cert), x_start_chain, x_start_cert, x_append,
	x_end_cert, x_end_chain, x_get_pkey
};

static int low_read(void *c, unsigned char *b, size_t n)
{
	return ((struct tls *)c)->rd(b, n);
}

static int low_write(void *c, const unsigned char *b, size_t n)
{
	return ((struct tls *)c)->wr((uint8_t *)b, n);
}

static void setup(struct tls *t)
{
	static const uint16_t suites[] = {
		BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
		BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
		BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
		BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
	};
	br_ssl_engine_context *e = &t->cc.eng;
	uint8_t seed[32];

	br_ssl_client_zero(&t->cc);
	br_ssl_engine_set_versions(e, BR_TLS12, BR_TLS12);
	br_ssl_engine_set_suites(e, suites, sizeof(suites) / sizeof(*suites));
	br_ssl_engine_set_hash(e, br_sha1_ID, &br_sha1_vtable);
	br_ssl_engine_set_hash(e, br_sha256_ID, &br_sha256_vtable);
	br_ssl_engine_set_hash(e, br_sha384_ID, &br_sha384_vtable);
	br_ssl_engine_set_hash(e, br_sha512_ID, &br_sha512_vtable);
	br_ssl_engine_set_prf_sha256(e, &br_tls12_sha256_prf);
	br_ssl_engine_set_prf_sha384(e, &br_tls12_sha384_prf);
	br_ssl_engine_set_ec(e, &br_ec_all_m31);
	br_ssl_engine_set_rsavrfy(e, &br_rsa_i31_pkcs1_vrfy);
	br_ssl_engine_set_ecdsa(e, &br_ecdsa_i31_vrfy_asn1);
	br_ssl_engine_set_gcm(e, &br_sslrec_in_gcm_vtable,
			      &br_sslrec_out_gcm_vtable);
	br_ssl_engine_set_aes_ctr(e, &br_aes_ct_ctr_vtable);
	br_ssl_engine_set_ghash(e, &br_ghash_ctmul);
	br_ssl_engine_set_chapol(e, &br_sslrec_in_chapol_vtable,
				 &br_sslrec_out_chapol_vtable);
	br_ssl_engine_set_chacha20(e, &br_chacha20_ct_run);
	br_ssl_engine_set_poly1305(e, &br_poly1305_ctmul_run);

	t->x.vtable = &any_cert_vtable;
	br_ssl_engine_set_x509(e, &t->x.vtable);
	br_ssl_engine_set_buffer(e, t->buf, sizeof(t->buf), 0);
	rnd_bytes(seed, sizeof(seed));
	br_ssl_engine_inject_entropy(e, seed, sizeof(seed));
}

struct tls *tls_open(const char *host, tls_io rd, tls_io wr, int *err)
{
	struct tls *t = os_mem_alloc(sizeof(*t));
	struct in_addr a;

	*err = 0;
	if (!t)
		return NULL;
	memset(t, 0, sizeof(*t));
	t->rd = rd;
	t->wr = wr;
	setup(t);
	/* an address is not a name in the sense of TLS */
	if (br_ssl_client_reset(&t->cc, inet_aton(host, &a) ? NULL : host, 0)) {
		br_sslio_init(&t->io, &t->cc.eng, low_read, t, low_write, t);
		if (br_sslio_flush(&t->io) == 0)
			return t;
	}
	*err = br_ssl_engine_last_error(&t->cc.eng);
	os_mem_free(t);
	return NULL;
}

int tls_read(struct tls *t, uint8_t *b, int n)
{
	int r = br_sslio_read(&t->io, b, n);

	if (r > 0)
		return r;
	/* some servers just close the connection at the end */
	n = br_ssl_engine_last_error(&t->cc.eng);
	return n == BR_ERR_OK || n == BR_ERR_IO ? 0 : -1;
}

int tls_write(struct tls *t, const uint8_t *b, int n)
{
	return br_sslio_write_all(&t->io, b, n) == 0 &&
	       br_sslio_flush(&t->io) == 0 ? n : -1;
}

void tls_close(struct tls *t)
{
	memset(t, 0, sizeof(*t));
	os_mem_free(t);
}
