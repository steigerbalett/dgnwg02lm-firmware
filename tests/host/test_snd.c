/* Eigene Toene: echte sounds.c auf einem nachgebauten Flash (nur 1 -> 0, Loeschen in 4-KB-Schritten). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/sounds.c"
static unsigned long now; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t; } void pm_reboot_soc(void) {}
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
static uint8_t FL[0x1000000]; static mdev_t dev; static int outside, writes, fail_at = -1;
static struct partition_entry PM = { 7, 0, "musicfw", 0x200000, 0xe00000, 1 }; static int have = 1;
struct partition_entry *part_get_layout_by_name(const char *n, short *i) { return have && !strcmp(n, "musicfw") ? &PM : NULL; }
void part_to_flash_desc(struct partition_entry *p, flash_desc_t *f) { f->fl_dev = 0; f->fl_start = p->start; f->fl_size = p->size; }
mdev_t *flash_drv_open(int d) { return &dev; }
static void range(uint32_t a, uint32_t n) { if (a < 0x200000 || a + n > 0x1000000) { outside++; exit(printf("FAIL: Zugriff ausserhalb 0x%x\n", a)); } }
int flash_drv_erase(mdev_t *d, unsigned long a, unsigned long n) { range(a, n); if (a % 4096 || n % 4096) outside++; memset(FL + a, 0xff, n); return 0; }
int flash_drv_write(mdev_t *d, const uint8_t *b, uint32_t n, uint32_t a) { range(a, n); if (writes++ == fail_at) return -1; for (uint32_t i = 0; i < n; i++) FL[a + i] &= b[i]; return 0; }
int flash_drv_read(mdev_t *d, uint8_t *b, uint32_t n, uint32_t a) { range(a, n); memcpy(b, FL + a, n); return 0; }
static int playing; void siren_stop(void) { playing = 0; } int siren_active(void) { return playing; } int siren_find(const char *s) { int i = snd_find(s); return !strcmp(s, "alarm") ? 0 : i < 0 ? -1 : TONES + i; }
static int fails; static char msg[160]; static uint8_t pcm[0x1c0000];
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int put(const char *name, uint32_t n, uint32_t stop) { uint32_t o = 0; msg[0] = 0; if (snd_begin(n, name, msg, sizeof msg)) return -1;
	while (o < n) { uint32_t c = 1 + rand() % 2048; if (c > n - o) c = n - o; if (o >= stop || snd_data(pcm + o, c, msg, sizeof msg)) { snd_abort(); return -2; } o += c; }
	if (snd_end(msg, sizeof msg)) { snd_abort(); return -3; } return 0; }
static void reboot(void) { memset(own_tones, 0, sizeof own_tones); snd_init(); }
static int used(void) { int n = 0; for (int i = 0; i < SND_SLOTS; i++) n += own_tones[i].samples != 0; return n; }
int main(void) {
	srand(5); for (unsigned i = 0x200000; i < sizeof FL; i++) FL[i] = i * 31 + (i >> 8); memset(FL, 0xa5, 0x200000); for (unsigned i = 0; i < sizeof pcm; i++) pcm[i] = i * 17 + (i >> 9);
	reboot(); EXPECT(!used() && snd_max_samples() == 915456, "fremder Inhalt im Speicher: alle Plaetze frei, je %.1f s", snd_max_samples() / (double)SND_RATE);
	int16_t b[256]; playing = 1; EXPECT(!put("Klingel \303\274ben", 100000, ~0u) && !playing && !snd_read(0, 1000, b, 256) && !memcmp(b, pcm + 2000, 512), "gespeichert und gelesen: %s", msg);
	uint32_t mx = snd_max_samples() * 2; EXPECT(!put("Lang", mx, ~0u) && !snd_read(1, mx / 2 - 256, b, 256) && !memcmp(b, pcm + mx - 512, 512), "laengster Ton: %u Bytes", mx);
	EXPECT(put("zu lang", mx + 2, ~0u) == -1 && put("ungerade", 101, ~0u) == -1 && put("leer", 0, ~0u) == -1, "falsche Groessen abgelehnt");
	EXPECT(!put("Dritter", 2, ~0u), "kuerzester Ton"); reboot(); EXPECT(used() == 3 && snd_find("Klingel \303\274ben") == 0 && own_tones[1].samples == mx / 2, "nach dem Neustart noch da");
	EXPECT(put("alarm", 100, ~0u) == -1 && put("", 100, ~0u) == -1 && put("a\"b", 100, ~0u) == -1 && put("a\\b", 100, ~0u) == -1 && put("a\nb", 100, ~0u) == -1 && put("T\374r", 100, ~0u) == -1 && put("T\303", 100, ~0u) == -1 && put("123456789012345678901234", 100, ~0u) == -1 && used() == 3, "ungueltige Namen abgelehnt, zuletzt: %s", msg);
	EXPECT(!put("Lang", 5000, ~0u) && used() == 3 && own_tones[1].samples == 2500, "gleicher Name ersetzt den Ton");
	EXPECT(put("Vierter", 300000, 150000) == -2 && used() == 3, "Abbruch: Platz bleibt frei"); reboot(); EXPECT(used() == 3, "auch nach dem Neustart");
	EXPECT(put("Lang", 300000, 0) == -2 && own_tones[1].samples == 2500, "Abbruch vor dem ersten Byte: alter Ton bleibt"); EXPECT(put("Lang", 300000, 1000) == -2 && !own_tones[1].samples && used() == 2, "Abbruch beim Ersetzen: Platz frei"); reboot(); EXPECT(used() == 2, "auch nach dem Neustart");
	fail_at = writes + 5; EXPECT(put("Kaputt", 50000, ~0u) == -2 && strstr(msg, "Schreiben") && used() == 2, "Schreibfehler: %s", msg);
	for (int i = 0; i < 6; i++) { char n[8]; sprintf(n, "T%d", i); put(n, 3000, ~0u); } EXPECT(used() == 8 && put("Neunter", 3000, ~0u) == -1 && strstr(msg, "belegt"), "alle Plaetze belegt: %s", msg);
	playing = 1; EXPECT(!snd_delete(3) && !playing && used() == 7 && snd_delete(3) < 0 && snd_delete(8) < 0 && snd_delete(-1) < 0, "Loeschen"); reboot(); EXPECT(used() == 7 && !put("Neunter", 3000, ~0u) && snd_find("Neunter") == 3, "geloeschter Platz wird wieder benutzt");
	FL[0x200008] ^= 4; reboot(); EXPECT(snd_find("Klingel \303\274ben") < 0 && used() == 7, "beschaedigter Kopf: Platz gilt als frei");
	int clean = 1; for (int i = 0; i < 0x200000; i++) clean &= FL[i] == 0xa5; EXPECT(clean && !outside, "nie ausserhalb der Musik-Partition geschrieben");
	have = 0; reboot(); EXPECT(!snd_max_samples() && put("x", 100, ~0u) == -1 && !used(), "ohne Partition: %s", msg);
	printf("%s\n", fails ? "FEHLER" : "ALLE EIGENE-TOENE-TESTS OK"); return fails != 0; }
