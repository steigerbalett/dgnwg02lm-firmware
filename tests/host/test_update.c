/* Update aus Home Assistant: echte update.c, ohne Netz. Mit Netz: test_api.py. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#undef DGW_VERSION
#define DGW_VERSION "0.7.0"
#include <setjmp.h>
#include "../../app/src/update.c"
/* util.c mit einem Neustart, der sich beobachten laesst */
static jmp_buf restarted; void pm_reboot_soc(void) { longjmp(restarted, 1); }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
#define reboot_later util_reboot_later
#define rebooting util_rebooting
#include "../../app/src/util.c"
#undef reboot_later
#undef rebooting
struct dgw_cfg cfg; volatile int rebooting; static uint32_t now; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t; }
static int begins, aborts, written, end_rc, begin_rc, reboots, note, jobs, job_inst, st, changed; static uint32_t job_ip;
int ota_begin(uint32_t t, char *m, int l) { if (begin_rc) { snprintf(m, l, "Es laeuft schon ein Update"); return -1; } begins++; written = 0; return 0; } int ota_data(const uint8_t *d, uint32_t n, char *m, int l) { written += n; if (d[0] == 0xee) { snprintf(m, l, "kein Abbild"); return -1; } return 0; } int ota_end(char *m, int l) { snprintf(m, l, end_rc ? "Pruefsumme falsch" : "geschrieben"); return end_rc; } void ota_abort(void) { aborts++; }
void restart_note(int w) { note = w; } void reboot_later(int ms) { reboots++; } void led_status(int m) {} void ha_state_changed(void) { changed++; } int stream_state(void) { return st; } static char job_url[CFG_URL]; void stream_update(const char *u, int i, uint32_t p) { jobs++; job_inst = i; job_ip = p; strcpy(job_url, u); }
/* der Zigbee-Chip */
static char jn_v[16] = "26.10.0.1"; static int jn_e, jn_begins, jn_aborts, jn_rc, jn_written; const char *jn_version(void) { return jn_v; } int jn_empty(void) { return jn_e; }
int jn_flash_begin(uint32_t t, int ee, char *m, int l) { if (jn_rc == 1) { snprintf(m, l, "JN5169 ist beschaeftigt"); return -1; } jn_begins++; jn_written = 0; jn_v[0] = 0; return ee ? -1 : 0; } int jn_flash_data(const uint8_t *d, uint32_t n, char *m, int l) { jn_e = 1; jn_written += n; if (jn_rc == 2) { snprintf(m, l, "Schreiben fehlgeschlagen"); return -1; } return 0; }
int jn_flash_end(char *m, int l) { if (jn_rc == 3) { snprintf(m, l, "Pruefung fehlgeschlagen"); return -1; } jn_e = 0; snprintf(m, l, "Zigbee-Firmware geschrieben"); return 0; } void jn_flash_abort(void) { jn_aborts++; }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
/* eine Datei mit dem Text an der Stelle at, in Stuecken von n Bytes */
#define G (at[UPD_GW])
#define Z (at[UPD_ZIGBEE])
static const char *look_at(int what, const char *head, const char *text, int pos, int n) { static uint8_t f[20000]; int rc = 0; for (int i = 0; i < 20000; i++) f[i] = "DGN 1.2"[i * 7 % 7]; if (*head) memcpy(f, head, 4); memcpy(f + pos, text, strlen(text) + 1); at[what].latest[0] = 0; job = what; update_open(0, 20000); for (int i = 0; i < 20000 && !rc; i += n) rc = update_data(f + i, n < 20000 - i ? n : 20000 - i); update_close(0, NULL); return at[what].latest; }
static const char *look(const char *text, int pos, int n) { return look_at(UPD_GW, "", text, pos, n); }
int main(void) {
	EXPECT(ver_newer("0.7.1", "0.7.0") && ver_newer("0.10.0", "0.9.9") && ver_newer("1.0.0", "0.99.0") && ver_newer("0.7.0.1", "0.7.0") && !ver_newer("0.7.0", "0.7.0") && !ver_newer("0.6.9", "0.7.0") && !ver_newer("0.7", "0.7.0") && ver_newer("0.99999999999", "0.7.0") && ver_newer("0.8.0", "0.8.0-test5") && !ver_newer("0.8.0-test5", "0.8.0") && ver_newer("0.8.0-test10", "0.8.0-test9") && ver_newer("0.8.1-test1", "0.8.0") && !ver_newer("0.8.0-test5", "0.8.0-test5") && !ver_newer("", "") && ver_newer("26.10.0.2", "0"), "Versionsvergleich");
	int bad = 0; for (int n = 1; n < 60; n++) for (int at = 5000; at < 5040; at++) bad += strcmp(look("DGNWG02LM Firmware 0.12.3 gestartet", at, n), "0.12.3") != 0; EXPECT(!bad, "Version in beliebig zerteilten Daten gefunden");
	EXPECT(!strcmp(look("DGDGNWG02LM Firmware 1.2.3\r\n", 77, 33), "1.2.3") && !strcmp(look("DGNWG02LM Firmware DGNWG02LM Firmware 1.2.4", 77, 33), "1.2.4"), "aehnlicher Text davor stoert nicht"); EXPECT(!look("DGNWG02LM Firmware ", 77, 100)[0] && strstr(G.result, "keine Firmware"), "fremde Datei: %s", G.result);
	EXPECT(!strcmp(look("DGNWG02LM Firmware 1.2.33333333333333333333333333", 77, 100), "1.2.33333333333"), "zu lange Nummer wird abgeschnitten"); strcpy(G.latest, "0.6.6"); EXPECT(!update_available(UPD_GW), "aeltere Version wird nicht angeboten"); strcpy(G.latest, "0.7.1"); EXPECT(update_available(UPD_GW), "neuere wird angeboten");
	/* jede Suche ist sofort zu Ende */
#define STEP(t) (job = -1, update_step(t))
	for (int k = 0; k < 2; k++) { now = k ? 4294967295u - 60000 : 1000; G.next_at = G.asked = jobs = 0;  G.latest[0] = 0; cfg.upd_url[0] = 0; for (int i = 0; i < 1000; i++) STEP(now += 1000); EXPECT(!jobs, "ohne Adresse keine Suche"); now = k ? 4294967295u - 60000 : 1000;
		strcpy(cfg.upd_url, "http://ha/dgw.bin"); int t = 0; while (!jobs && t < 1000) { STEP(now += 1000); t++; } EXPECT(t >= 120 && t <= 122 && !job_inst, "erste Suche nach %d s", t); t = 0; jobs = 0; while (!jobs && t < 100000) { STEP(now += 1000); t++; } EXPECT(t >= 1799 && t <= 1802, "nichts gefunden: neuer Versuch nach %d min", t / 60);
		strcpy(G.latest, "0.7.1"); jobs = 0; STEP(now += 1000); while (!jobs) STEP(now += 1000); jobs = t = 0; while (!jobs && t < 100000) { STEP(now += 1000); t++; } EXPECT(t >= 21599 && t <= 21602, "sonst alle %d h", t / 3600); jobs = 0; update_check(UPD_GW); st = 1; STEP(now); EXPECT(!jobs, "waehrend einer Ansage nicht"); st = 0; STEP(now); EXPECT(jobs == 1, "danach sofort"); }
	EXPECT(!strcmp(look("DGNWG02LM Firmware 0.8.0-test5\r\n", 77, 9), "0.8.0-test5") && !update_available(UPD_ZIGBEE), "Testversion gefunden: %s", G.latest);
	/* Installieren: beginnt mit dem naechsten Schritt */
#define INSTALL(w) (update_install(w), update_step(now += 1000))
	uint8_t b[1000] = { 0 }; update_peer(77); jobs = 0; update_install(UPD_GW); EXPECT(!jobs && update_busy() && update_percent(UPD_GW) == 0 && update_percent(UPD_ZIGBEE) < 0, "Installieren vorgemerkt"); st = 1; update_step(now); EXPECT(jobs == 1 && job_inst && job_ip == 77, "  beginnt auch waehrend einer Ansage"); st = 0;
	update_install(UPD_GW); update_check(UPD_GW); update_step(now += EVERY_MS + 1000); EXPECT(jobs == 1, "waehrenddessen nichts Neues");
	changed = 0; update_open(1, 100000); int max = 0; for (int i = 0; i < 100; i++) { update_data(b, 1000); if (update_percent(UPD_GW) > max) max = update_percent(UPD_GW); } EXPECT(written == 100000 && max >= 95 && max <= 100 && changed > 15 && changed < 25, "Fortschritt bis %d %%, %d Meldungen", max, changed); update_close(1, NULL); EXPECT(reboots == 1 && note == WHY_UPDATE && update_percent(UPD_GW) == 100, "fertig: Neustart");
	jobs = 0; update_install(UPD_ZIGBEE); for (int i = 0; i < 100; i++) update_step(now += EVERY_MS); EXPECT(!jobs && update_percent(UPD_GW) == 100, "bis zum Neustart nichts anderes");
	job = installing = -1; INSTALL(UPD_GW); update_open(1, 5000); update_data(b, 1000); update_close(1, "Verbindung unterbrochen"); EXPECT(aborts == 1 && !update_busy() && reboots == 1 && !strcmp(G.result, "Verbindung unterbrochen"), "abgebrochen: altes Programm laeuft weiter");
	INSTALL(UPD_GW); update_open(1, 5000); b[0] = 0xee; EXPECT(update_data(b, 1000) < 0, "Pruefung lehnt ab"); update_close(1, ""); EXPECT(aborts == 2 && !update_busy() && reboots == 1 && !strcmp(G.result, "kein Abbild"), "  Meldung: %s", G.result); b[0] = 0; INSTALL(UPD_GW); update_open(1, 1000); update_data(b, 1000); end_rc = -1; update_close(1, NULL); EXPECT(!update_busy() && reboots == 1 && !strcmp(G.result, "Pruefsumme falsch"), "  Meldung: %s", G.result);
	INSTALL(UPD_GW); begin_rc = 1; aborts = 0; EXPECT(update_open(1, 1000) < 0, "Upload im Browser laeuft"); update_close(1, ""); EXPECT(!aborts && !update_busy(), "  der wird nicht gestoert: %s", G.result); begin_rc = 0; INSTALL(UPD_GW); EXPECT(update_open(1, -1) < 0, "ohne Dateigroesse"); update_close(1, ""); EXPECT(!aborts && !update_busy(), "  Meldung: %s", G.result);
	/* Firmware des Zigbee-Chips */
	const char *H = "\x0f\x03\x00\x0b", *V = "Version: 26.10.0.2\r\n"; char t[200];
	EXPECT(!update_available(UPD_ZIGBEE) && !strcmp(update_latest(UPD_ZIGBEE), "26.10.0.1"), "Zigbee: noch nichts gesucht, zeigt %s", update_latest(UPD_ZIGBEE));
	bad = 0; memcpy(t, V, 21); memset(t + 20, 'x', 100); strcpy(t + 120, "lumi.gw_router.v1"); for (int n = 1; n < 60; n++) for (int p = 5000; p < 5040; p++) bad += strcmp(look_at(UPD_ZIGBEE, H, t, p, n), "26.10.0.2") != 0; EXPECT(!bad && update_available(UPD_ZIGBEE) && !strcmp(Z.result, "Version 26.10.0.2 gefunden"), "Zigbee: Version in beliebig zerteilten Daten gefunden");
	strcpy(t, "lumi.gw_router.v1 und danach Version: 26.10.0.3 "); EXPECT(!strcmp(look_at(UPD_ZIGBEE, H, t, 77, 13), "26.10.0.3"), "  auch in anderer Reihenfolge");
	EXPECT(!look_at(UPD_ZIGBEE, H, V, 77, 500)[0] && strstr(Z.result, "keine Router-Firmware"), "ohne Namen des Routers: %s", Z.result); EXPECT(!look_at(UPD_ZIGBEE, "\x0f\x03\x00\x0c", t, 77, 500)[0] && !look_at(UPD_ZIGBEE, "MRVL", t, 77, 1)[0], "falscher Anfang (auch die Gateway-Firmware): abgelehnt"); EXPECT(!look(t, 77, 500)[0], "Zigbee-Datei an der Adresse des Gateways: abgelehnt");
	jobs = 0; cfg.upd_zb[0] = 0; update_install(UPD_ZIGBEE); update_check(UPD_ZIGBEE); EXPECT(!update_busy() && !Z.asked, "ohne Adresse passiert nichts"); strcpy(cfg.upd_zb, "http://ha/zigbee.bin"); update_changed(UPD_ZIGBEE); update_changed(UPD_GW); jobs = 0; update_step(now); EXPECT(jobs == 1 && !strcmp(job_url, cfg.upd_url), "beide suchen: zuerst das Gateway"); update_step(now); EXPECT(jobs == 1, "  nur eins auf einmal"); update_open(0, 100); update_close(0, NULL); update_step(now); EXPECT(jobs == 2 && !strcmp(job_url, "http://ha/zigbee.bin") && !job_inst, "  dann der Zigbee-Chip"); update_open(0, 100); update_close(0, ""); EXPECT(Z.asked, "  eine Ansage kam dazwischen: danach noch einmal"); Z.asked = 0;
	strcpy(jn_v, "26.10.0.1"); strcpy(t, "Version: 26.10.0.2 lumi.gw_router.v1"); look_at(UPD_ZIGBEE, H, t, 77, 500); reboots = begins = jn_aborts = 0; INSTALL(UPD_ZIGBEE); EXPECT(update_percent(UPD_ZIGBEE) == 0 && update_percent(UPD_GW) < 0 && update_open(1, 10000) == 0 && !update_installed(UPD_ZIGBEE)[0], "Zigbee installieren"); for (int i = 0; i < 10; i++) update_data(b, 1000); EXPECT(update_percent(UPD_ZIGBEE) >= 90 && jn_written == 10000 && !begins && !strcmp(update_installed(UPD_ZIGBEE), "0"), "  schreibt in den Zigbee-Chip, nicht in den Speicher des Gateways"); update_close(1, NULL); EXPECT(!update_busy() && !reboots && !reboot_hold && !jn_aborts && strstr(Z.result, "geschrieben"), "  fertig, das Gateway laeuft weiter: %s", Z.result); strcpy(jn_v, "26.10.0.2"); EXPECT(!update_available(UPD_ZIGBEE) && !strcmp(update_latest(UPD_ZIGBEE), "26.10.0.2"), "  danach ist nichts Neues mehr da");
	/* scheitert es nach dem Loeschen, versucht er es noch viermal */
	for (int how = 0; how < 3; how++) { uint32_t t0 = now; int tries_ = 1; strcpy(jn_v, "26.10.0.1"); jn_e = 0; jn_begins = jn_aborts = jobs = 0; INSTALL(UPD_ZIGBEE); while (update_busy() && tries_ < 99) { jn_rc = how == 1 ? 2 : how == 2 ? 3 : 0; update_open(1, 5000); int rc = update_data(b, 1000); update_close(1, rc < 0 ? "" : how == 0 ? "Verbindung unterbrochen" : NULL); if (update_busy()) { tries_++; if (!reboot_hold) fails++; } } EXPECT(tries_ == 5 && jobs == 5 && jn_begins == 5 && jn_aborts == (how == 2 ? 0 : 5) && !reboot_hold && now - t0 >= 80000 && now - t0 < 90000, "Fehler nach dem Loeschen (%s): %d Versuche in %u s", Z.result, tries_, (now - t0) / 1000); EXPECT(update_available(UPD_ZIGBEE) && !strcmp(update_installed(UPD_ZIGBEE), "0"), "  das Update steht weiter bereit"); }
	jn_rc = 2; INSTALL(UPD_ZIGBEE); update_open(1, 5000); update_data(b, 1000); update_close(1, ""); EXPECT(update_busy(), "zweiter Anlauf"); jn_rc = 0; update_open(1, 5000); update_data(b, 1000); update_close(1, NULL); EXPECT(!update_busy() && !jn_e && !reboot_hold, "  gelingt");
	jobs = 0; jn_rc = 1; INSTALL(UPD_ZIGBEE); update_open(1, 5000); update_close(1, ""); EXPECT(!update_busy() && jobs == 1 && strstr(Z.result, "beschaeftigt"), "vor dem Loeschen gescheitert: kein zweiter Versuch (%s)", Z.result); INSTALL(UPD_ZIGBEE); update_close(1, "Server nicht erreichbar"); EXPECT(!update_busy() && jobs == 2, "Server weg: ebenso"); jn_rc = 0;
	/* ein Neustart wartet, bis der Zigbee-Chip fertig ist, aber nicht ewig */
	for (int k = 0; k < 2; k++) { uint32_t t0 = now; reboot_hold = k; reboot_ms = 1500; if (!setjmp(restarted)) reboot_main(0); EXPECT(k ? now - t0 > 299000 && now - t0 < 303000 : now - t0 == 1500, "Neustart %s nach %u s", k ? "mit haengendem Zigbee-Chip" : "sonst", (now - t0) / 1000); }
	printf(fails ? "%d FEHLER\n" : "ALLE TESTS OK\n", fails); return fails != 0;
}
