/* Uhrzeit und Sommerzeit: echte clock.c gegen die C-Bibliothek des PCs */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../app/src/clock.c"
struct dgw_cfg cfg; char dev_ip[16]; static uint32_t up; uint32_t uptime_s(void) { return up; } static char saved[80]; static int saves;
static char asked_for[70]; static int asks; void netz_time(const char *s) { strcpy(asked_for, s); asks++; }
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
	memset(zones, 0, sizeof zones); strcpy(cfg.tz, tz[0]); clock_init(); setenv("TZ", tz[0], 1); tzset(); EXPECT(same(1782000000), "Zeitzone nach dem Neustart aus dem Speicher");
	strcpy(cfg.tz, "Quatsch"); clock_init(); EXPECT(same(1782000000), "gespeicherter Unsinn: die uebliche Zeitzone"); saves = 0;
	EXPECT(clock_zone("CET-1x") < 0 && !saves && same(1782000000) && !clock_zone("UTC0") && saves == 1 && !strcmp(cfg.tz, "UTC0") && !clock_zone("") && saves == 2 && !cfg.tz[0] && same(1782000000), "Zeitzone von Hand, leer = die uebliche");
	/* der naechste Zeitpunkt zu einer Uhrzeit: gegen Abzaehlen Minute fuer Minute */
	for (unsigned i = 0; i < 4; i++) { static const char *z[] = { "CET-1CEST,M3.5.0,M10.5.0/3", "UTC0", "EST5EDT,M3.2.0,M11.1.0", "<+1245>-12:45<+1345>,M9.5.0/2:45,M4.1.0/3:45" }; int bad = 0, n = 0, late = 0; setenv("TZ", z[i], 1); tzset(); clock_zone(z[i]);
		for (uint32_t day = 1767225600; day < 1767225600 + 366 * 86400u; day += 7 * 3600 + 613) for (int min = 7; min < 1440; min += 143, n++) {
			uint32_t got = clock_next(day, min), t = day, end = day + 50 * 3600; struct tm m, e; int was = 9999; for (; t < end; t++) { time_t x = t, y = t - 3600; if (t % 60 == 0 || t == day) { localtime_r(&x, &m); localtime_r(&y, &e); int cur = m.tm_hour * 60 + m.tm_min, gap = was < min && cur > min;
				if ((cur == min && (t != day || !m.tm_sec) && !(e.tm_hour == m.tm_hour && e.tm_min == m.tm_min)) || gap) { late += gap; break; } was = cur; t += 59 - t % 60; } }
			if (got != t && bad++ < 3) printf("%u, Minute %d: %u statt %u\n", day, min, got, t); }
		EXPECT(!bad && n > 10000 && late < 10, "%s: naechster Zeitpunkt stimmt %d Mal, %d Mal faellt er in die Umstellung", z[i], n, late); }
	setenv("TZ", tz[0], 1); tzset(); clock_zone(tz[0]);
	{ struct clock c; uint32_t a = clock_next(1774717200, 150); clock_local(a, &c); EXPECT(c.day == 29 && c.month == 3 && c.hour == 3 && !c.min && !c.sec, "2:30 Uhr gibt es am 29.3.2026 nicht: %02d:%02d", c.hour, c.min); }
	/* wer die Uhrzeit sagt */
	base = 0; up = 0; cfg.ha_direct = 1; clock_step(); strcpy(dev_ip, "1.2.3.4"); up = 119; clock_step(); EXPECT(!asks, "Home Assistant hat 2 Minuten Zeit"); up = 120; clock_step(); clock_step(); EXPECT(asks == 1 && !strcmp(asked_for, "pool.ntp.org"), "dann fragt das Gateway einmal %s", asked_for);
	strcpy(cfg.ntp, "fritz.box"); clock_server(); EXPECT(asks == 2 && !strcmp(asked_for, "fritz.box"), "anderer Server"); asked = asks = 0; clock_set(1782000000, NULL); clock_step(); clock_server(); EXPECT(!asks && clock_now(), "die Uhrzeit ist bekannt: keine Frage");
	base = 0; cfg.ha_direct = 0; up = 1; clock_step(); EXPECT(asks == 1, "MQTT: sofort");
	printf("%s\n", fails ? "FEHLER" : "ALLE UHR-TESTS OK"); return fails != 0; }
