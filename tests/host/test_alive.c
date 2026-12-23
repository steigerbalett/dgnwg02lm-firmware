/* Ueberwachung, Einrichtungs-WLAN und Senden mit Grenze: echte alive.c und setup.c auf einer nachgebauten Uhr, die wie im
 * Geraet nach 49,7 Tagen wieder bei 0 beginnt. */
#include <stdio.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/alive.c"
#define ms setup_ms
#include "../../app/src/setup.c"
#undef ms
static unsigned long long now; static jmp_buf out; static int why, strobes, ips, dead, gap, gap_max, free_now = 300000; static unsigned long long stop_at;
unsigned long host_ms(void) { return (uint32_t)now; } unsigned long long xTaskGetTotalTickCount(void) { return now; }
static void (*work)(void);
void os_thread_sleep(unsigned long t) { now += t; gap += t; if (gap > gap_max) gap_max = gap; if (work) work(); if (stop_at && now >= stop_at) longjmp(out, 2); }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
int wdt_drv_init(void) { return 0; } static mdev_t dev; mdev_t *wdt_drv_open(const char *n) { return &dev; } int wdt_drv_set_timeout(mdev_t *d, uint32_t t) { return t > 15; } int wdt_drv_start(mdev_t *d) { return 0; } int wdt_drv_strobe(mdev_t *d) { strobes++; gap = 0; return 0; }
struct dgw_cfg cfg; volatile int rebooting;

/* Einstellungen im Flash; cut: nach so vielen Schreibvorgaengen faellt der Strom aus */
static char P[2][8]; static int cut = -1, writes, noted, rebooted; static jmp_buf dark;
static char *slot(const char *m, const char *k) { return !strcmp(m, "network") && !strcmp(k, "configured") ? P[0] : !strcmp(m, "dgw") && !strcmp(k, "setup_tmp") ? P[1] : (abort(), P[0]); }
int psm_get_single(const char *m, const char *k, char *o, unsigned l) { char *p = slot(m, k); if (!p[0]) return -1; snprintf(o, l, "%s", p); return 0; }
int psm_set_single(const char *m, const char *k, const char *v) { if (writes == cut) longjmp(dark, 1); writes++; strcpy(slot(m, k), v); return 0; }
void restart_note(int w) { noted = w; } void reboot_later(int ms) { rebooted = ms; longjmp(out, 3); }
/* Einrichtungs-WLAN: Netz erst nach 4 s bereit; Fragen an den DNS-Server aus ask */
static int uap_from = 4, opened, early, answers; static unsigned long long uap_at; int is_uap_started(void) { return now >= uap_at; }
int lwip_socket(int a, int b, int c) { if (now < uap_at) early++; opened++; return 5; } int lwip_bind(int f, struct sockaddr *a, int n) { return 0; } int lwip_close(int f) { return 0; }
static const uint8_t *ask; static int ask_n, reply_n; static uint8_t reply[400]; void os_thread_sleep(unsigned long t);
int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t) { if (ask) return 1; os_thread_sleep(1000); return 0; }
int lwip_recvfrom(int f, void *b, int n, int fl, struct sockaddr *a, socklen_t *l) { int k = ask_n < n ? ask_n : n; memcpy(b, ask, k); ask = 0; return k; } int lwip_sendto(int f, const void *b, int n, int fl, const struct sockaddr *a, int l) { memcpy(reply, b, n); reply_n = n; answers++; return n; }
static short rssi; static int rssi_rc; int wlan_get_current_rssi(short *r) { *r = rssi; return rssi_rc; }
void crash_note(int w) { why = w; } void pm_reboot_soc(void) { longjmp(out, 1); } void wlan_check_ip(void) { ips++; }
/* Gegenstelle: nimmt cap Bytes, dann nichts mehr; alle refill ms wieder welche */
static int cap, refill, broken; static unsigned long long last_fill; static long taken;
int lwip_send(int fd, const void *b, int n, int f) { if (!(f & MSG_DONTWAIT)) return -1; if (refill && now - last_fill >= refill) { cap += 500; last_fill = now; } if (broken || !cap) return -1; if (n > cap) n = cap; cap -= n; taken += n; return n; }
int lwip_getsockopt(int fd, int l, int o, void *v, socklen_t *n) { *(int *)v = broken ? 104 : EWOULDBLOCK; return 0; }
static int fails; static unsigned long long used_from, used_to; static void user(void) { if (now >= used_from && now <= used_to && now % 30000 < 1000) setup_used(); }
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static void all(void) { int i; for (i = 0; i < ALIVE_N; i++) if (i != dead) alive(i); }
/* laeuft bis zum Neustart (1) oder bis zum Ende der Zeit (2) */
static int run(unsigned long long from, unsigned long long ms_n) { int r; now = from; stop_at = from + ms_n; why = -1; strobes = gap = gap_max = 0; memset((void *)seen, 0, sizeof(seen)); if (!(r = setjmp(out))) alive_main(0); stop_at = 0; return r; }
#define DAY 86400000ULL
#define WRAP 4294967296ULL
#ifdef DGW_MINI
/* Initial-Version per SWD aufgespielt: "confirmed" stammt noch von der Firmware davor */
int main(void) {
	int r;
	work = all; dead = -1;
	for (int c = 0; c < 2; c++) {
		cfg.confirmed = c; cfg.setup_auto = 0; strcpy(P[0], "1"); P[1][0] = 0; alive_wlan(0); r = run(1000, DAY);
		EXPECT(r == 1 && now > 180000 && now < 190000 && setup_state() == SETUP_SHORT, "ohne WLAN, Firmware %sbestaetigt: Einrichtungs-WLAN nach %llu s", c ? "" : "nicht ", now / 1000);
	}
	printf(fails ? "FEHLER\n" : "ALLE TESTS OK\n");
	return !!fails;
}
#else
int main(void) {
	static char big[100000]; int r; unsigned long long t;
	work = all; dead = -1; alive_wlan(1);
	r = run(1000, 1200 * DAY); EXPECT(r == 2 && strobes > 1000000 && gap_max <= 5000, "ueber drei Jahre Betrieb, 24 Zeitueberlaeufe: kein Neustart, Watchdog alle 5 s bedient (%d mal)", strobes);
	EXPECT(uptime_s() == (1000 + 1200 * DAY) / 1000, "Laufzeit zaehlt weiter: %lu Tage", (unsigned long)uptime_s() / 86400);
	for (dead = 0; dead < ALIVE_N; dead++) { alive(dead); r = run(WRAP - 200000, DAY); (void)r; }
	for (int d = 0; d < ALIVE_N; d++) { /* haengt ab einem Zeitpunkt kurz vor dem Ueberlauf */
		dead = d; now = WRAP - 100000; memset((void *)seen, 0, sizeof(seen)); alive(d); int s = -1; t = now;
		while (s < 0 && now < t + DAY) { now += 5000; all(); s = alive_stuck(ms()); }
		EXPECT(s == d && now - t > 300000 && now - t <= 306000, "Aufgabe %d haengt ueber den Zeitueberlauf hinweg: nach %llu s erkannt", d, (now - t) / 1000); }
	dead = 1; r = run(1000, DAY); EXPECT(r == 2, "nicht gestartete Aufgabe (Home Assistant ueber MQTT) loest nichts aus"); dead = -1;
	alive_wlan(0); r = run(WRAP - 600000, DAY); EXPECT(r == 1 && why == ALIVE_N && now > WRAP + 1200000 && now < WRAP + 1210000, "ohne WLAN: Neustart nach %llu min", (now - (WRAP - 600000)) / 60000);
	alive_wlan(1); work = 0; now = 5000;
	cap = 1 << 30; r = net_send(3, big, sizeof(big), 2000); EXPECT(!r && taken == sizeof(big), "Senden am Stueck");
	cap = 3000; t = now; taken = 0; r = net_send(3, big, sizeof(big), 10000); EXPECT(r < 0 && now - t >= 10000 && now - t < 10100, "Gegenstelle liest nicht mehr: Abbruch nach %llu ms", now - t);
	cap = 0; refill = 900; taken = 0; last_fill = now; r = net_send(3, big, 5000, 2000); EXPECT(!r && taken == 5000, "langsame Gegenstelle bekommt alles");
	cap = 0; refill = 1900; taken = 0; last_fill = t = now; r = net_send(3, big, sizeof(big), 2000); EXPECT(r < 0 && now - t > 200000 && now - t < 204100, "zu langsame wird getrennt, nach %llu s", (now - t) / 1000); refill = 0;
	broken = 1; t = now; r = net_send(3, big, 100, 10000); EXPECT(r < 0 && now == t, "getrennte Verbindung: sofort Ende"); broken = 0;
	/* Einrichtungs-WLAN, wenn das Heim-WLAN weg ist */
	work = all; dead = -1; strcpy(P[0], "1"); P[1][0] = 0; cfg.setup_auto = cfg.confirmed = 1; EXPECT(setup_state() == SETUP_NO && !writes, "normaler Start, nichts geschrieben");
	alive_wlan(0); r = run(WRAP - 600000, DAY); EXPECT(r == 1 && why == ALIVE_N && now > WRAP + 300000 && now < WRAP + 310000 && setup_state() == SETUP_SHORT, "15 min ohne WLAN: Einrichtungs-WLAN auf Zeit");
	now = WRAP - 100000; uap_at = now + uap_from * 1000; limited = 1; r = setjmp(out); if (!r) setup_main(0); EXPECT(!early && opened == 1, "DNS-Server wartet, bis das Einrichtungs-WLAN laeuft"); EXPECT(r == 3 && noted == WHY_SETUP_END && now >= WRAP + 200000 && now < WRAP + 202000 && setup_state() == SETUP_NO, "nach 5 min wieder das alte WLAN");
	used_at = 0; now = WRAP - 100000; uap_at = 0; setup_open(); r = setjmp(out); if (!r) { used_from = now + 60000; used_to = now + 1200000; work = user; setup_main(0); } EXPECT(r == 3 && now >= WRAP + 1665000 && now < WRAP + 1705000, "wird die Seite benutzt, bleibt es bis 10 min nach dem letzten Aufruf"); work = all;
	setup_open(); strcpy(P[0], "1"); EXPECT(setup_state() == SETUP_NO && P[1][0] == '0', "neues WLAN eingetragen, Strom sofort weg: normaler Start");
	P[0][0] = P[1][0] = 0; EXPECT(setup_state() == SETUP_STAY, "neues Geraet: Einrichtungs-WLAN bleibt"); strcpy(P[0], "0"); strcpy(P[1], "0"); EXPECT(setup_state() == SETUP_STAY, "Taste 10 s: Einrichtungs-WLAN bleibt");
	for (int w = 0; w < 2; w++) for (cut = 0; cut < 3; cut++) { /* Stromausfall bei jedem Schreibvorgang */
		volatile int s; int c = cut; strcpy(P[0], w ? "0" : "1"); strcpy(P[1], w ? "1" : "0"); writes = 0; if (!setjmp(dark)) { if (w) setup_done(); else setup_open(); }
		cut = -1; s = setup_state(); int s2 = setup_state(); cut = c; EXPECT(s != SETUP_STAY && s == s2, "Strom weg nach %d Schreibvorgaengen beim %s: %s", c, w ? "Beenden" : "Oeffnen", s ? "Einrichtungs-WLAN auf Zeit" : "normaler Start"); }
	cut = -1; cfg.confirmed = 0; strcpy(P[0], "1"); strcpy(P[1], "0"); r = run(1000, DAY); EXPECT(r == 1 && now > 1800000 && setup_state() == SETUP_NO, "Firmware hatte noch nie WLAN: Neustart wie bisher, kein Einrichtungs-WLAN");
	cfg.confirmed = 1; cfg.setup_auto = 0; r = run(1000, DAY); EXPECT(r == 1 && now > 1800000 && setup_state() == SETUP_NO, "abgeschaltet: Neustart nach 30 min wie bisher"); cfg.setup_auto = 1;
	alive_wlan(1);
	/* Captive Portal: jeder Name zeigt auf das Gateway */
	{ static const uint8_t q[] = "\x12\x34\x01\x00\x00\x01\x00\x00\x00\x00\x00\x01\x11" "connectivitycheck\x07" "gstatic\x03" "com\x00\x00\x01\x00\x01\x00\x00\x29\x04\xd0\x00\x00\x00\x00\x00\x00"; int qn = sizeof(q) - 1, e = qn - 11; uint8_t b[320];
	  limited = 0; ask = q; ask_n = qn; stop_at = now + 90000000; work = all; r = setjmp(out); if (!r) setup_main(0); stop_at = 0; EXPECT(r == 2, "ohne Zeitgrenze bleibt das Einrichtungs-WLAN offen");
	  EXPECT(answers == 1 && reply_n == e + 16 && !memcmp(reply, "\x12\x34\x85\x80\x00\x01\x00\x01\x00\x00\x00\x00", 12) && !memcmp(reply + 12, q + 12, e - 12) && !memcmp(reply + e, "\xc0\x0c\x00\x01\x00\x01\x00\x00\x00\x05\x00\x04\xc0\xa8\x0a\x01", 16), "DNS: Name bekommt die Adresse 192.168.10.1");
	  memcpy(b, q, qn); b[e - 3] = 28; EXPECT(dns_answer(b, qn) == e && b[7] == 0 && !(b[3] & 15), "DNS: Frage nach IPv6: Name gibt es, Adresse nicht"); memcpy(b, q, qn); b[2] = 0x81; EXPECT(!dns_answer(b, qn), "DNS: auf Antworten antwortet es nicht");
	  int bad = 0; for (int n = 0; n < qn; n++) { uint8_t *h = malloc(n + 16); memcpy(h, q, n); int k = dns_answer(h, n); bad += (n < e && k) || k > n + 16; free(h); } srand(3); for (int i = 0; i < 300000; i++) { int n = rand() % 304; uint8_t *h = malloc(n + 16); for (int j = 0; j < n; j++) h[j] = rand() % (i % 3 ? 256 : 20); if (n > 12) { h[2] = 1; h[4] = 0; h[5] = 1; } int k = dns_answer(h, n); bad += k > n + 16; free(h); } EXPECT(!bad, "DNS: abgeschnittene und zufaellige Fragen schaden nicht"); }
	rssi = -57; EXPECT(wlan_rssi() == -57, "WLAN-Signal"); rssi = 5; r = wlan_rssi(); rssi = -300; r |= wlan_rssi(); rssi = -57; rssi_rc = 1; r |= wlan_rssi(); rssi_rc = 0; alive_wlan(0); r |= wlan_rssi(); EXPECT(!r, "unsinnige Werte, Fehler oder kein WLAN: unbekannt");
	printf(fails ? "%d FEHLER\n" : "ALLE TESTS OK\n", fails); return fails != 0;
}
#endif
