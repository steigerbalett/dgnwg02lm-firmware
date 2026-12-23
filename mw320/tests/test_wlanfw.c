/* Entpackt die gepackte Firmware des WLAN-Chips mit dem Code des SDK, in kleinen Stuecken
 * wie der Treiber, und vergleicht sie mit dem Original.
 * Aufruf: test_wlanfw <wlanfw.bin> <Original> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <xz_stream.h>
#include <decompress.h>


static uint8_t *load(const char *name, long *n)
{
	FILE *f = fopen(name, "rb");
	uint8_t *b;

	fseek(f, 0, SEEK_END);
	*n = ftell(f);
	rewind(f);
	b = malloc(*n);
	if (fread(b, 1, *n, f) != (size_t)*n)
		exit(1);
	return b;
}

int main(int argc, char **argv)
{
	static uint8_t in[512], out[2048];
	struct xz_buf s;
	long n, m, at = 8, done = 0;
	uint8_t *p = load(argv[1], &n), *o = load(argv[2], &m);
	uint32_t len, got;
	int rc = 0;

	memcpy(&len, p + 4, 4);
	if (memcmp(p, "WLFW", 4) || len > n - 8 || xz_uncompress_init(&s, in, out))
		return printf("FAIL: Kopf\n"), 1;
	while (rc == XZ_OK) {
		uint32_t k = s.in_pos == s.in_size ? (n - at < 512 ? n - at : 512) : 0;

		if (k)
			memcpy(in, p + at, k);
		at += k;
		rc = xz_uncompress_stream(&s, in, k, out, sizeof(out), &got);
		if (done + got > m || memcmp(o + done, out, got))
			return printf("FAIL: anders ab %ld\n", done), 1;
		done += got;
	}
	xz_uncompress_end();
	printf("%s: %ld von %ld Bytes gleich, Ende %d\n", rc == XZ_STREAM_END && done == m ? "ok" : "FAIL", done, m, rc);
	return !(rc == XZ_STREAM_END && done == m);
}
