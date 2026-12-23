/* Echte sign.c auf dem PC: test_sign <oeffentlicher Schluessel hex> <Datei>, gibt 1, 0 oder -1 aus */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/sign.c"
void alive_feed(void) {} void os_thread_sleep(unsigned long t) {}
static uint8_t file[1100000]; static uint32_t len;
static int rd(uint8_t *b, uint32_t n, uint32_t at) { if (at + n > len) return -1; memcpy(b, file + at, n); return 0; }
int main(int argc, char **argv) {
	uint8_t key[65]; unsigned v; for (int i = 0; i < 65; i++) { sscanf(argv[1] + 2 * i, "%2x", &v); key[i] = v; }
	for (int i = 2; i < argc; i++) { FILE *f = fopen(argv[i], "rb"); len = fread(file, 1, sizeof file, f); fclose(f); printf("%d\n", sign_check(len, rd, key)); }
	return 0; }
