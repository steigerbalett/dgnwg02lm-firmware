#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dgw.h"
#include "table.h"
extern uint8_t FL[0x1000000]; extern int fl_writes, fl_fail_at, fl_cut, fl_ops, playing, told; void part_first(void); void part_restart(void); uint32_t boot2(void);
#define ota_restart() (ota_abort(), part_restart())
#define A 0xa000u
#define B 0x16a000u
static uint32_t other(void) { return boot2() == A ? B : A; }
static uint8_t *load(const char *p, long *n) { FILE *f = fopen(p, "rb"); fseek(f, 0, 2); *n = ftell(f); rewind(f); uint8_t *b = malloc(*n); fread(b, 1, *n, f); fclose(f); return b; }
static int run(const uint8_t *img, long n, int maxchunk, char *msg) {
	int rc; long off = 0;
	ota_restart();
	rc = ota_begin(n, msg, 160);
	if (rc) return rc;
	while (off < n) { int c = 1 + rand() % maxchunk; if (c > n - off) c = n - off;
		if ((rc = ota_data(img + off, c, msg, 160))) { ota_abort(); return rc; } off += c; }
	return ota_end(msg, 160);
}
int fails;
/* sign.c selbst prueft test_sign.py. Hier: Es bekommt genau die Datei, und solange es nicht zustimmt, hat die Bank keinen Kopf */
static const uint8_t *want; static int sign_rc, sign_ok, headless; static const uint8_t pub[65] = { 4 };
void sign_look(uint32_t bank) { headless = 1; for (int i = 0; i < 200; i++) headless &= FL[bank + i] == 0xff; }
const char *sign_text(int rc) { return rc == SIGN_NONE ? "nicht unterschrieben" : "Unterschrift falsch"; } int sign_check(uint32_t len, int (*read)(uint8_t *b, uint32_t n, uint32_t at), const uint8_t *key) { static uint8_t b[512]; uint32_t a, n; sign_ok = key == pub; for (a = 0; a < len; a += n) { n = len - a < 512 ? len - a : 512; sign_ok &= !read(b, n, a) && !memcmp(b, want + a, n); } sign_ok &= !read(b, 8, 196) && !memcmp(b, want + 196, 8); sign_look(other()); return sign_rc; }
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } else { printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } } while (0)
/* Kennung ueberall unkenntlich machen und die Pruefsummen der Segmente neu rechnen */
static void foreign(uint8_t *b, long n) {
	const char *m = "DGNWG02LM Firmware"; long i; int s, segs = *(uint32_t *)(b + 12);
	for (i = 0; i + 20 < n; i++) if (!memcmp(b + i, m, strlen(m))) b[i] = 'Q';
	for (s = 0; s < segs; s++) { uint32_t *h = (uint32_t *)(b + 20 + 20 * s); h[4] = crc32_mrvl(b + h[1], h[2], 0); } }
static uint32_t size_of(uint32_t start) { struct table t[2], *p = NULL; for (int i = 0; i < 2; i++) { memcpy(&t[i], FL + 0x4000 + 0x1000 * i, sizeof t[i]); if (table_ok(&t[i]) && (!p || t[i].gen > p->gen)) p = &t[i]; }
	for (int i = 0; p && i < p->n; i++) if (p->e[i].start == start) return p->e[i].size; return 0; }
static void tone(int slot, const char *name, uint32_t bytes) { struct snd_hdr h = { SND_MAGIC, bytes, ~bytes }; uint32_t a = 0x200000 + slot * SND_ROOM; strcpy(h.name, name); memcpy(FL + a, &h, sizeof h); for (uint32_t i = 0; i < bytes; i++) FL[a + SND_DATA + i] = i * 7 + slot; }
static int tone_ok(const char *name, int seed, uint32_t bytes) { int16_t b[256]; int s = snd_find(name); if (s < 0 || own_tones[s].samples != bytes / 2) return 0;
	for (uint32_t p = 0; p + 256 <= bytes / 2; p += 256) { if (snd_read(s, p, b, 256)) return 0; for (int i = 0; i < 512; i++) if (((uint8_t *)b)[i] != (uint8_t)((p * 2 + i) * 7 + seed)) return 0; } return 1; }
/* wie vom Werk, mit einer laufenden Firmware in Bank A und Toenen in den Plaetzen der Maske */
static void fresh(const uint8_t *img, long n, int tones) { fl_cut = -1; ota_abort(); memset(FL, 0xff, sizeof FL); part_first(); memcpy(FL + A, img, n); memset(FL + 0x10a000, 0x11, 0x60000); for (int i = 0; i < 8; i++) if (tones >> i & 1) { char s[8]; sprintf(s, "Ton%d", i); tone(i, s, 150000 + 100 * i); } snd_init(); told = 0; }
/* Firmwares ueber 600 KB: layout.c vergroessert die Baenke */
static void grow(const uint8_t *img, long n) {
	char msg[160]; long N = 1000000; int rc, i, ok, cuts; uint8_t *big = malloc(N); memcpy(big, img, n); for (long k = n; k < N; k++) big[k] = k * 13;
	/* das letzte Teil der Firmware ans Ende der Datei, damit wirklich der ganze Platz geprueft wird */
	{ uint32_t segs = *(uint32_t *)(big + 12), *h = (uint32_t *)(big + 20 + 20 * (segs - 1)); memmove(big + N - h[2], img + h[1], h[2]); h[1] = N - h[2]; }
	fresh(img, n, 0); rc = run(img, n, 3000, msg); EXPECT(!rc && size_of(A) == 0x96000 && size_of(0xaa000) == 0x60000 && snd_slots() == 8, "kleine Firmware: Aufteilung bleibt");
	fresh(img, n, 0x85); playing = 1; rc = run(big, N, 3000, msg);
	EXPECT(!rc && boot2() == B && size_of(A) == BANK_MAX && size_of(B) == BANK_MAX && !size_of(0xa0000) && !size_of(0xaa000) && size_of(0x10a000) == 0x30000 && size_of(0x13a000) == 0x30000 && size_of(0x3c0000) == 7 * SND_ROOM && !memcmp(FL + B, big, N), "1000 KB: Baenke vergroessert, Firmware in Bank B (%s)", msg);
	EXPECT(!playing && told && snd_slots() == 7 && tone_ok("Ton0", 0, 150000) && tone_ok("Ton2", 2, 150200) && tone_ok("Ton7", 7, 150700), "Toene noch da, der aus dem ersten Platz ist umgezogen"); for (i = 0, ok = 1; i < 0x60000; i++) ok &= FL[0x10a000 + i] == 0x11; EXPECT(ok, "wififw nicht angefasst");
	rc = run(big, N, 3000, msg); EXPECT(!rc && boot2() == A && !memcmp(FL + A, big, N), "die naechste kommt in Bank A, mit 1000 KB (%s)", msg); for (i = 0, ok = 1; i < 0x60000; i++) ok &= FL[0x10a000 + i] == 0x11; EXPECT(ok && !memcmp(FL + B, big, N), "und laesst Bank B und wififw in Ruhe");
	ota_restart(); rc = fw_switch_to_other(msg, 160); EXPECT(!rc && boot2() == B, "Bankwechsel mit grossen Baenken (%s)", msg);
	fresh(img, n, 0xff); rc = run(big, N, 3000, msg); EXPECT(!rc && snd_slots() == 7 && snd_find("Ton0") < 0 && tone_ok("Ton1", 1, 150100), "alle 8 Plaetze belegt: nur der erste Ton geht verloren");
	fresh(img, n, 3); strcpy((char *)FL + 0x4000 + 16 + 24 * 4 + 2, "wichtig"); { struct table t; memcpy(&t, FL + 0x4000, sizeof t); uint32_t l = table_seal(&t); memcpy(FL + 0x4000, &t, l); } part_restart(); uint8_t *copy = malloc(sizeof FL); memcpy(copy, FL, sizeof FL); rc = run(big, N, 3000, msg);
	EXPECT(rc && strstr(msg, "Aufteilung") && !memcmp(copy, FL, sizeof FL), "fremde Partition im Weg: nichts geschrieben (%s)", msg); ota_abort(); rc = run(img, n, 3000, msg); EXPECT(!rc, "eine kleine Firmware geht dort weiter");
	/* Strom weg nach jedem einzelnen Schreibbefehl: Es startet immer eine vollstaendige Firmware, und danach klappt es */
	fresh(img, n, 1); fl_cut = 1 << 30; fl_ops = 0; ota_begin(N, msg, 160); cuts = fl_ops; for (i = 0, ok = 1; i <= cuts; i += i > cuts - 8 ? 1 : 1 + rand() % 40) {
		fresh(img, n, 1); fl_cut = i; fl_ops = 0; ota_begin(N, msg, 160); uint32_t b = boot2(); ok &= b == A && !memcmp(FL + A, img, n); fl_cut = -1; ota_restart(); snd_init(); ok &= !run(big, N, 200000, msg) && boot2() == B && tone_ok("Ton0", 0, 150000); int k = 0; for (int j = 0; j < SND_SLOTS; j++) k += own_tones[j].samples != 0; ok &= k == 1; if (!ok) { printf("Schritt %d von %d: %s\n", i, cuts, msg); break; } }
	EXPECT(ok, "Strom weg beim Vergroessern, an jeder Stelle der Tabelle (%d Schreibbefehle)", cuts);
	fresh(img, n, 0); fl_cut = 1 << 30; fl_ops = 0; run(img, n, 3000, msg); cuts = fl_ops; for (i = cuts - 12, ok = 1; i <= cuts; i++) { srand(9); fresh(img, n, 0); fl_cut = i; fl_ops = 0; run(img, n, 3000, msg); uint32_t b = boot2(); ok &= b == A || (b == B && !memcmp(FL + B, img, n)); }
	EXPECT(ok && fl_cut == cuts, "Strom weg am Ende eines Updates: eine der beiden Firmwares startet"); fl_cut = -1; free(big); free(copy);
}
int main(int argc, char **argv) {
	char msg[160]; long n; int rc;
	uint8_t *img = load(argv[1], &n);
	srand(1);
	memset(FL, 0xff, sizeof FL); part_first();
	cfg.confirmed = 1;
	rc = run(img, n, 3000, msg);
	EXPECT(rc == 0 && boot2() == B && !memcmp(FL + B, img, n) && cfg.confirmed == 0, "dgw.bin in Zufalls-Stuecken -> Bank B aktiv (%s)", msg);
	EXPECT(ota_begin(n, msg, 160) != 0 && fw_switch_to_other(msg, 160) != 0 && boot2() == B, "bis zum Neustart kein zweites Update und kein Bankwechsel, das traefe die laufende Firmware (%s)", msg);
	rc = run(img, n, 7, msg);
	EXPECT(rc == 0 && boot2() == A, "erneut mit 1..7-Byte-Stuecken -> Bank A aktiv (%s)", msg);
	uint8_t *bad = malloc(n); memcpy(bad, img, n); bad[n / 2] ^= 1;
	uint32_t before = boot2();
	rc = run(bad, n, 1460, msg);
	EXPECT(rc != 0 && boot2() == before, "1 Bit gekippt -> abgelehnt, Bank bleibt (%s)", msg);
	memcpy(bad, img, n); bad[0] = 'X';
	rc = run(bad, n, 1460, msg);
	EXPECT(rc != 0 && boot2() == before, "falsche Kennung -> abgelehnt (%s)", msg);
	rc = run(img, n - 100, 1460, msg);
	EXPECT(rc != 0 && boot2() == before, "abgeschnittene Datei -> abgelehnt (%s)", msg);
	memcpy(bad, img, n); foreign(bad, n);
	rc = run(bad, n, 1460, msg);
	EXPECT(rc != 0 && boot2() == before && strstr(msg, "DGNWG02LM"), "gueltige Firmware fuer ein anderes Geraet -> abgelehnt (%s)", msg);
	rc = run(bad, n, 1, msg);
	EXPECT(rc != 0 && boot2() == before, "ebenso in 1-Byte-Stuecken (%s)", msg);
	{ uint32_t o = other(); memset(FL + o, 0x77, 0x96000); memset(bad, 0x55, n);
	  rc = run(bad, n, 1460, msg); long i, k = 0; for (i = 0; i < 0x96000; i++) k += FL[o + i] != 0x77;
	  EXPECT(rc != 0 && !k, "ganz andere Datei: die andere Bank bleibt unveraendert (%s)", msg); }
	rc = ota_begin(0x100001, msg, 160);
	EXPECT(rc != 0, "zu gross -> abgelehnt (%s)", msg);
	memcpy(bad, img, n); *(uint32_t *)(bad + 20 + 20 + 4) += 4;  /* XIP seg offset */
	rc = run(bad, n, 1460, msg);
	EXPECT(rc != 0 && boot2() == before, "XIP-Segment an falscher Stelle -> abgelehnt (%s)", msg);
	fl_writes = 0; fl_fail_at = 20; before = boot2();
	rc = run(img, n, 1460, msg); fl_fail_at = -1;
	EXPECT(rc != 0 && boot2() == before, "Flash-Schreibfehler -> abgelehnt (%s)", msg);
	rc = run(img, n, 1460, msg);
	EXPECT(rc == 0, "danach wieder normal moeglich (%s)", msg);
	ota_restart(); rc = fw_switch_to_other(msg, 160);
	EXPECT(rc == 0, "Bankwechsel zurueck (%s)", msg);
	EXPECT(fw_switch_to_other(msg, 160) != 0 && ota_begin(n, msg, 160) != 0, "danach erst der Neustart (%s)", msg);
	/* Bank nach einem abgebrochenen Update, wie sie die Taste, die Weboberflaeche und der Rueckfall vorfinden */
	for (int k = 0; k < 6; k++) { long cut[] = { 200, 5000, 100000, n / 2, n - 1000, n - 1 }, off = 0; before = boot2(); ota_restart(); ota_begin(n, msg, 160);
		while (off < cut[k]) { int c = cut[k] - off > 1460 ? 1460 : cut[k] - off; if (ota_data(img + off, c, msg, 160)) break; off += c; } ota_abort();
		rc = fw_switch_to_other(msg, 160); EXPECT(off == cut[k] && rc != 0 && boot2() == before, "Update nach %ld Bytes abgebrochen -> kein Bankwechsel (%s)", cut[k], msg); }
	{ uint32_t o = other(); memset(FL + o, 0xff, 0x96000); memcpy(FL + o, img, n); FL[o + n / 2] ^= 4; before = boot2();
	  rc = fw_switch_to_other(msg, 160); EXPECT(rc != 0 && boot2() == before, "1 Bit gekippt -> kein Bankwechsel (%s)", msg);
	  memcpy(bad, img, n); foreign(bad, n); memcpy(FL + o, bad, n); rc = fw_switch_to_other(msg, 160); EXPECT(rc != 0 && boot2() == before, "Firmware fuer ein anderes Geraet -> kein Bankwechsel (%s)", msg);
	}
	memcpy(bad, img, n); { uint32_t *s = (uint32_t *)(bad + 20); s[1] = 0xc8; s[2] = 0xffffff80; } rc = run(bad, n, 1460, msg); EXPECT(rc != 0 && strstr(msg, "ausserhalb"), "Segmentlaenge 0xffffff80 laeuft ueber -> abgelehnt (%s)", msg); ota_abort();
	memset(FL + other(), 0xff, 16); before = boot2();
	rc = fw_switch_to_other(msg, 160);
	EXPECT(rc != 0 && boot2() == before, "leere andere Bank -> kein Wechsel (%s)", msg);
	/* Update von GitHub: braucht eine Unterschrift */
	fresh(img, n, 0); want = img;
	for (int k = 0; k < 5; k++) { uint32_t o = other(); long off = 0, stop = k == 4 ? n - 1 : n; sign_rc = k == 0 ? SIGN_NONE : k == 1 ? SIGN_WRONG : SIGN_OK; sign_ok = headless = 0; fl_writes = 0; rc = ota_begin(n, msg, 160); ota_need(pub);
		while (!rc && off < stop) { int c = 1 + rand() % 1460; if (c > stop - off) c = stop - off; rc = ota_data(img + off, c, msg, 160); off += c; }
		if (k == 2) { sign_look(o); EXPECT(!rc && headless, "alles da, noch nicht geprueft: aus der Bank startet nichts"); ota_abort(); rc = fw_switch_to_other(msg, 160); EXPECT(rc && boot2() != o, "  auch nicht nach einem Abbruch (%s)", msg); continue; }
		rc = ota_end(msg, 160); if (k == 3) { EXPECT(!rc && sign_ok && headless && boot2() == o && !memcmp(FL + o, img, n), "Unterschrift gueltig: eingespielt (%s)", msg); ota_restart(); continue; }
		if (k < 2) EXPECT(sign_ok, "geprueft wird genau die Datei, der Anfang aus dem RAM"); sign_look(o); EXPECT(rc && headless && boot2() != o && fw_switch_to_other(msg, 160), "%s: abgelehnt, die Bank bleibt leer (%s)", k == 4 ? "unvollstaendig" : k ? "Unterschrift falsch" : "nicht unterschrieben", msg); }
	fresh(img, n, 0); sign_rc = SIGN_WRONG; sign_ok = 0; rc = run(img, n, 1460, msg); EXPECT(!rc && !sign_ok, "Datei aus dem Browser: braucht keine");
	free(bad); grow(img, n);
	printf("%s\n", fails ? "FEHLER" : "ALLE OTA-TESTS OK");
	return fails != 0;
}
