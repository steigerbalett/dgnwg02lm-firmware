/* Uhrzeit und Sommerzeit: echte clock.c gegen die C-Bibliothek des PCs */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../app/src/clock.c"
struct dgw_cfg cfg; static uint32_t up; uint32_t uptime_s(void) { return up; } static char saved[80]; static int saves;
int psm_set_single(const char *m, const char *k, const char *v) { strcpy(saved, v); saves++; return 0; }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int same(uint32_t t) { struct clock c; struct tm m; time_t x = t; localtime_r(&x, &m); if (clock_local(t, &c)) return 0;
	int ok = c.year == m.tm_year + 1900 && c.month == m.tm_mon + 1 && c.day == m.tm_mday && c.hour == m.tm_hour && c.min == m.tm_min && c.sec == m.tm_sec && c.wday == m.tm_wday;
	if (!ok) printf("%u: %d-%d-%d %d:%d:%d (%d), richtig %s", t, c.year, c.month, c.day, c.hour, c.min, c.sec, c.wday, asctime(&m)); return ok; }
int main(void) {
	static const char *tz[] = { "CET-1CEST,M3.5.0,M10.5.0/3", "UTC0", "GMT0BST,M3.5.0/1,M10.5.0", "EST5EDT,M3.2.0,M11.1.0", "AEST-10AEDT,M10.1.0,M4.1.0/3", "<+0330>-3:30", "<-03>3", "EET-2EEST,M3.5.0/3,M10.5.0/4",
		"<+1245>-12:45<+1345>,M9.5.0/2:45,M4.1.0/3:45", "<-02>2<-01>,M3.5.0/-1,M10.5.0/0", "IST-1GMT0,M10.5.0,M3.5.0/1", "NZST-12NZDT,M9.5.0,M4.1.0/3" };
	struct clock c; const uint32_t T0 = 1577923200, T1 = 3600000000u; /* 2020-01-02 bis 2084 */
	EXPECT(!clock_now() && clock_local(clock_now(), &c) < 0, "vor der ersten Nachricht ist die Zeit unbekannt");
	clock_set(1000, tz[0]); EXPECT(!clock_now(), "Unsinn wird nicht uebernommen");
	for (unsigned i = 0; i < sizeof tz / sizeof *tz; i++) {
		int bad = 0, n = 0, last = -1; setenv("TZ", tz[i], 1); tzset(); clock_set(1766484000, tz[i]); srand(i);
		for (uint32_t t = T0; t < T1 && bad < 3; t += 7200) { struct tm m; time_t x = t; localtime_r(&x, &m);	/* rund um jede Umstellung jede Minute */
			if (last >= 0 && m.tm_isdst != last) for (uint32_t k = t - 7300; k < t + 60; k += 59) { bad += !same(k); n++; } last = m.tm_isdst; }
		for (int k = 0; k < 200000 && bad < 3; k++, n++) bad += !same(T0 + (uint32_t)((uint64_t)rand() * (T1 - T0) / RAND_MAX));
		EXPECT(!bad && !strcmp(saved, tz[i]), "%s: %d Zeitpunkte gleich", tz[i], n); }
	saves = 0; static const char *wrong[] = { "", "CET", "C-1", "CET-1CEST", "CET-1CEST,J60,J300", "CET-1CEST,M13.5.0,M10.5.0", "CET-1CEST,M3.5.0", "CET-1CEST,M3.5.0,M10.5.0/3x", "CET-999", "<CET-1", "CET-1CEST,M3.6.0,M10.5.0" };
	int ok = 1; for (unsigned i = 0; i < sizeof wrong / sizeof *wrong; i++) { clock_set(1766484000, wrong[i]); ok &= !saves; if (saves) { printf("angenommen: %s\n", wrong[i]); break; } } EXPECT(ok && same(1766484000), "unbekannte Regeln: die bisherige Zeitzone bleibt");
	clock_set(1766484000, tz[0]); saves = 0; clock_set(1766484000, tz[0]); EXPECT(!saves, "gleiche Zeitzone: kein Schreiben in den Flash"); up = 3600; clock_local(clock_now(), &c); EXPECT(c.year == 2025 && c.month == 12 && c.day == 23 && c.hour == 12 && !c.min && c.wday == 2, "die Uhr laeuft weiter: %d-%d-%d %02d:%02d", c.year, c.month, c.day, c.hour, c.min);
	memset(&zone, 0, sizeof zone); strcpy(cfg.tz, tz[0]); clock_init(); setenv("TZ", tz[0], 1); tzset(); EXPECT(same(1782000000), "Zeitzone nach dem Neustart aus dem Speicher");
	printf("%s\n", fails ? "FEHLER" : "ALLE UHR-TESTS OK"); return fails != 0; }
