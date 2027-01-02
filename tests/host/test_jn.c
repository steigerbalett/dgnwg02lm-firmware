#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dgw.h"
#include "mdev_uart.h"
#include "mock_jn.h"
void led_status(int m) {}
struct dgw_cfg cfg = { .zb_dbm = 10, .zb_on = 1 }; static int on_stored; void cfg_set_zb_on(int v) { cfg.zb_on = v; on_stored++; } static int stored; void cfg_set_zb_dbm(int v) { cfg.zb_dbm = v; stored++; }
static unsigned long now; static unsigned long free_at; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t ? t : 1; if (free_at && now >= free_at) { free_at = 0; jn_busy = 0; } }
int fails; 
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int flash(const uint8_t *img, long n, int ee, char *msg) {
	int rc = jn_flash_begin(n, ee, msg, 160); long o = 0;
	if (rc) return rc;
	while (o < n) { int c = 1 + rand() % 2048; if (c > n - o) c = n - o; if ((rc = jn_flash_data(img + o, c, msg, 160))) { jn_flash_abort(); return rc; } o += c; }
	return jn_flash_end(msg, 160); }
/* erst nach drei Fragen ohne Antwort gilt die Version nicht mehr */
#define FORGET (router = 0, jn_net(&ch), jn_net(&ch), jn_net(&ch), router = 1)
#define NO "nicht erkannt"
#define OLD ", neuer ist " JN_NEWEST
int main(int argc, char **argv) {
	char msg[200]; FILE *f = fopen(argv[1], "rb"); static uint8_t img[0x80010]; long n = fread(img, 1, sizeof img, f); fclose(f); int rc;
	srand(3); memset(jf, 0x5a, sizeof jf);
	pins[0] = 0; jn_hold(); EXPECT(pins[0] == 1 && !pins[1] && !resets, "gleich nach dem Einschalten: Chip im Reset, Boot-Pin high");
	jn_init();
	EXPECT(pins[0] == 1 && pins[1] == 1 && resets == 1 && !in_bl, "jn_init: normaler Start (Boot-Pin high, Reset gepulst)");
	rc = jn_info(msg, sizeof msg);
	EXPECT(rc == 0 && strstr(msg, "JN5169") && !in_bl && pins[0] == 1, "Chip-Info: %s, danach wieder normaler Start", msg);
	rc = flash(img, n, 1, msg);
	EXPECT(rc == 0 && !memcmp(jf, img + 4, n - 4) && ee_erased == 1 && !in_bl, "LumiRouter (%ld Bytes) geflasht und per Ruecklesen geprueft: %s", n, msg);
	bad_write_at = 50; writes = 0;
	rc = flash(img, n, 0, msg); bad_write_at = -1;
	EXPECT(rc != 0 && !in_bl, "Block geht verloren -> Pruefung schlaegt fehl: %s", msg);
	uint8_t bad[64]; memcpy(bad, img, 64); bad[0] = 0x0e;
	rc = flash(bad, 64, 0, msg);
	EXPECT(rc != 0 && !in_bl, "falscher Header -> abgelehnt: %s", msg);
	{ static uint8_t was[sizeof jf]; memcpy(was, jf, sizeof jf); int k = resets; rc = flash(bad, 64, 1, msg);
	  EXPECT(rc != 0 && !memcmp(was, jf, sizeof jf) && !jn_busy, "falsche Datei: der Chip wird nicht geloescht (%d Neustarts)", resets - k); }
	drop_reply_type = 0x07;
	rc = flash(img, n, 0, msg); drop_reply_type = -1;
	EXPECT(rc != 0 && !in_bl, "keine Antwort beim Loeschen -> Fehler: %s", msg);
	rc = flash(img, n - 1000, 0, msg);
	EXPECT(rc == 0, "kuerzere Datei geht auch (Laenge wird aus Upload genommen): %s", msg);
	{ int k;
	  read_status = 0xf7; rc = flash(img, n, 0, msg); read_status = 0; EXPECT(rc == 0 && strstr(msg, "gesperrt") && !memcmp(jf, img + 4, n - 4), "Flashen trotz Lesesperre: %s", msg);
	  flip_reads = 2; rc = flash(img, n, 0, msg); EXPECT(rc == 0 && strstr(msg, "geprueft"), "zwei gestoerte Antworten beim Pruefen: wiederholt, %s", msg);
	  ee_erased = app_erased = 0; k = resets; EXPECT(!jn_pair(msg, sizeof msg) && app_erased == 1 && !ee_erased && resets == k && !in_bl && !jn_busy, "Kopplung: der Router loescht sein Netz selbst und behaelt seinen Rahmenzaehler, %s", msg);
	  router = 0; EXPECT(!jn_pair(msg, sizeof msg) && ee_erased == 1 && strstr(msg, "sucht jetzt") && !in_bl && !jn_busy, "  antwortet er nicht, loescht der Bootloader: %s", msg); lost_id = 99; EXPECT(jn_pair(msg, sizeof msg) < 0 && strstr(msg, "keine Antwort") && !in_bl && !jn_busy, "  auch der nicht: %s", msg); lost_id = 0; router = 1;
	  { static char o[4000]; static const unsigned long f[] = { 1062345, 4294967295UL }; for (int i = 0; i < 2; i++) { char w[40]; snprintf(w, sizeof w, "\nRahmenzaehler %lu\n", f[i]); frames = f[i]; jn_diag(o, sizeof o); EXPECT(strstr(o, w) && !jn_busy && !baud, "Diagnose:%.*s", (int)strlen(w) - 1, w); }
	    EXPECT(!strstr(o, "Warteschlange"), "  Router vor 26.10.0.9: ohne Warteschlange"); queue_text = "Queue: max 05, over 00012, lost 00000"; jn_diag(o, sizeof o); EXPECT(strstr(o, "\nRahmenzaehler 4294967295\nWarteschlange: hoechstens 5 von 24, 12 mal mehr als 3, 0 verworfen\n") && !jn_busy && !baud, "  danach die Warteschlange");
	    queue_text = "Queue: max 24, over 99999, lost 99999"; jn_diag(o, sizeof o); EXPECT(strstr(o, "hoechstens 24 von 24, 99999 mal mehr als 3, 99999 verworfen\n"), "  groesste Werte"); queue_text = "Queue: max 2"; jn_diag(o, sizeof o); EXPECT(!strstr(o, "Warteschlange") && strstr(o, "Rahmenzaehler"), "  gestoerte Antwort wird nicht gezeigt"); for (int l = 60; l < 260; l++) { memset(o, 1, sizeof o); queue_text = "Queue: max 24, over 99999, lost 99999"; int w = jn_diag(o, l); if (w >= l || strlen(o) >= (size_t)l || o[l] != 1) { EXPECT(0, "  Puffer mit %d Bytes: %d", l, w); break; } } queue_text = NULL;
	    frames = 0; jn_diag(o, sizeof o); EXPECT(!strstr(o, "Rahmenzaehler"), "  aeltere Router kennen die Frage nicht"); router = 0; jn_diag(o, sizeof o); EXPECT(!strstr(o, "Rahmenzaehler") && strstr(o, "Chip-ID"), "  Router stumm"); router = 1; frames = 5; jn_busy = 1; jn_diag(o, sizeof o); EXPECT(!strstr(o, "Rahmenzaehler") && strstr(o, "belegt 1") && jn_busy == 1, "  waehrend des Flashens wird er nicht gefragt"); jn_busy = 0; jn_diag(o, 100); EXPECT(strlen(o) < 100, "  passt in kleinen Puffer"); frames = 0; }
	  k = resets; EXPECT(!jn_restart(msg, sizeof msg) && resets == k + 1 && !in_bl, "%s", msg); }
	/* Verhalten wie auf dem Geraet: Lesen und EEPROM-Loeschen verweigert (CRP 1) */
	locked = 1; {
	  rc = jn_info(msg, sizeof msg); EXPECT(rc == 0 && strstr(msg, "ab Werk gesperrt (ffffffde)"), "%s", msg);
	  app_erased = 0; rc = flash(img, n, 1, msg); EXPECT(rc == 0 && app_erased == 1 && strstr(msg, "laeuft") && !memcmp(jf, img + 4, n - 4) && !in_bl && !jn_busy, "Flashen mit Netz loeschen: %s", msg);
	  app_erased = 0; rc = flash(img, n, 0, msg); EXPECT(rc == 0 && !app_erased && strstr(msg, "laeuft"), "Flashen ohne Netz loeschen: %s", msg);
	  rc = jn_pair(msg, sizeof msg); EXPECT(rc == 0 && app_erased == 1 && !in_bl && !jn_busy, "Kopplung: %s", msg);
	  router = 0; rc = jn_pair(msg, sizeof msg); EXPECT(rc < 0 && strstr(msg, "antwortet nicht") && !jn_busy, "Kopplung ohne Router-Firmware: %s", msg);
	  rc = flash(img, n, 1, msg); EXPECT(rc == 0 && strstr(msg, "nicht geloescht") && !jn_busy, "Flashen, Router stumm: %s", msg); router = 1; }
	{ int ch, o; const char *z; static const char *const want[] = { "old", "search", "joined", "rejoin" }; /* gehoert der Router zu einem Netz? */
	  for (net_state = -1; net_state < 3; net_state++) { z = jn_net(&ch); EXPECT(!strcmp(z, want[net_state + 1]) && ch == (net_state == 1 ? 15 : 0) && !jn_busy, "Zigbee-Netz: %s, Kanal %d", z, ch); }
	  net_state = 1; o = uart_opens; for (int i = 0; i < 50; i++) { jn_net(&ch); if (baud) fails++; } EXPECT(uart_opens == o + 50 && ch == 15, "50 Abfragen: jede schliesst die Schnittstelle wieder, sie gehoert keinem Thread"); rc = jn_pair(msg, sizeof msg); z = jn_net(&ch); EXPECT(!rc && !strcmp(z, "search"), "nach dem Start der Kopplung: %s", z);
	  net_state = 1; jn_restart(msg, sizeof msg); z = jn_net(&ch); EXPECT(!strcmp(z, "joined"), "nach dem Neustart: %s", z); jn_busy = 1; { unsigned long t0 = now; z = jn_net(&ch); EXPECT(!strcmp(z, "busy") && jn_busy == 1 && now - t0 == 500, "waehrend des Flashens: %s nach %lu ms", z, now - t0); EXPECT(jn_restart(msg, sizeof msg) < 0 && jn_pair(msg, sizeof msg) < 0 && jn_info(msg, sizeof msg) < 0 && jn_flash_begin(n, 0, msg, sizeof msg) < 0 && jn_busy == 1 && !reboot_hold, "  alles andere wartet kurz und gibt auf: %s", msg); free_at = now + 300; z = jn_net(&ch); EXPECT(!strcmp(z, "joined") && !jn_busy, "  kurz belegt: die Frage wartet, %s", z); } router = 0; z = jn_net(&ch); EXPECT(!strcmp(z, "none") && !jn_busy, "andere Firmware auf dem Chip: %s", z); router = 1; net_state = -1; }
	{ int ch, d = 0; /* Sendeleistung, ab Version 26.10.0.3 */ static const struct { const char *s; int ch, known, dbm; } a[] = { { "Network: joined 15, +10 dBm", 15, 1, 10 }, { "Network: joined 26, -09 dBm", 26, 1, -9 }, { "Network: joined 11, +00 dBm", 11, 1, 0 }, { "Network: joined 15", 15, 0, 0 }, { "Network: joined 15, +1", 15, 0, 0 } };
	  net_state = 1; for (int i = 0; i < 5; i++) { net_text = a[i].s; EXPECT(!strcmp(jn_net(&ch), "joined") && ch == a[i].ch && jn_power(&d) == a[i].known && (!a[i].known || d == a[i].dbm), "Sendeleistung aus \"%s\": %d", a[i].s, d); }
	  net_text = a[0].s; jn_net(&ch); net_state = 0; jn_net(&ch); EXPECT(!jn_power(&d), "  nicht verbunden: keine Angabe"); net_text = NULL; net_state = -1; }
	{ int ch, d = 0; unsigned c0; /* antwortet der Koordinator? ab Version 26.10.0.5 */ static const struct { const char *s; int quiet; } a[] = { { "Network: joined 15, +10 dBm", -1 }, { "Network: joined 15, +10 dBm, ack --", -1 }, { "Network: joined 15, +10 dBm, ack 00", 0 }, { "Network: joined 15, -32 dBm, ack 01", 0 }, { "Network: joined 15, +10 dBm, ack 02", 8 }, { "Network: joined 26, +10 dBm, ack 09", 36 }, { "Network: joined 15, +10 dBm, ack 00", 0 } };
	  net_state = 1; for (unsigned i = 0; i < sizeof a / sizeof *a; i++) { int q0 = jn_quiet(); net_text = a[i].s; c0 = jn_changes(); EXPECT(!strcmp(jn_net(&ch), "joined") && jn_power(&d) && jn_quiet() == a[i].quiet && (a[i].quiet == q0 || jn_changes() != c0), "Koordinator aus \"%s\": %d min", a[i].s, jn_quiet()); }
	  net_text = a[4].s; jn_net(&ch); net_text = NULL; net_state = 2; jn_net(&ch); EXPECT(jn_quiet() == -1, "  Netz verloren: keine Angabe"); net_state = 1; net_text = a[5].s; jn_net(&ch); router = 0; for (int i = 0; i < 3; i++) jn_net(&ch); EXPECT(jn_quiet() == -1, "  Router stumm: keine Angabe"); router = 1; net_text = NULL; net_state = -1; }
	{ int ch; /* 26.10.0.5 zaehlt falsch, weil sie ihre Meldung nie sendet */ static const struct { const char *v; int quiet; } a[] = { { "Version: 26.10.0.5", -1 }, { "Version: 26.10.0.6", 8 }, { "Version: 26.10.0.50", 8 } };
	  for (int i = 0; i < 3; i++) { jn_restart(msg, sizeof msg); FORGET; ver_text = a[i].v; net_state = 1; net_text = "Network: joined 11, +10 dBm, ack 02"; EXPECT(!strcmp(jn_net(&ch), "joined") && ch == 11 && jn_quiet() == a[i].quiet, "Zaehler von \"%s\": %d min", a[i].v, jn_quiet()); } ver_text = NULL; net_text = NULL; net_state = -1; FORGET; ver_asked = 0; }
	{ int ch, i, o_; char v0[40]; /* welche Router-Firmware laeuft? */
	  jn_restart(msg, sizeof msg); net_state = -1; FORGET; EXPECT(!strcmp(jn_version_text(), NO), "keine Antwort: Version unbekannt");
	  jn_net(&ch); EXPECT(!strcmp(jn_version_text(), "26.10.0" OLD) && !ver_asked, "kennt das Netz nicht: %s", jn_version_text());
	  flash(img, n, 0, msg); EXPECT(!strcmp(jn_version_text(), NO), "nach dem Flashen neu fragen"); net_state = 1; jn_net(&ch); EXPECT(!strcmp(jn_version_text(), "26.10.0.1" OLD) && ver_asked == 1, "kennt die Frage nicht: %s", jn_version_text());
	  flash(img, n, 0, msg); ver_text = "Version: " JN_NEWEST; for (i = 0; i < 20; i++) jn_net(&ch); EXPECT(!strcmp(jn_version_text(), JN_NEWEST " (aktuell)") && ver_asked == 2, "antwortet: %s, %d-mal gefragt", jn_version_text(), ver_asked - 1);
	  router = 0; jn_net(&ch); jn_net(&ch); EXPECT(strstr(jn_version_text(), "aktuell"), "zweimal keine Antwort: Version gilt noch"); router = 1; FORGET; static const char *const odd[] = { "Version: ", "Version: abc", "Version: 1234567890.1234567890", "Vers", "" };
	  for (i = 0; i < 5; i++) { ver_text = odd[i]; jn_net(&ch); EXPECT(!strcmp(jn_version_text(), NO), "unbrauchbare Antwort \"%s\": bleibt unbekannt", odd[i]); }
	  ver_text = "xx Version: 27.1.0 "; jn_net(&ch); strcpy(v0, jn_version_text()); EXPECT(!strcmp(v0, "27.1.0"), "naechster Versuch klappt, neuer als bekannt: %s", v0);
	  static const char *const cmp[][2] = { { "26.9.9.9", OLD }, { "9.99", OLD }, { JN_NEWEST ".1", "" }, { "26.10.1", "" }, { "100.0.0.0", "" }, { "123456789.12345", "" } };
	  for (i = 0; i < 6; i++) { char a[60], w[60]; snprintf(a, sizeof a, "Version: %s", cmp[i][0]); snprintf(w, sizeof w, "%s%s", cmp[i][0], cmp[i][1]); FORGET; ver_text = a; jn_net(&ch); EXPECT(!strcmp(jn_version_text(), w), "Vergleich: %s", jn_version_text()); }
	  /* fuer Home Assistant fragt die Firmware von selbst: einmal je Minute, alle 20 s, solange etwas fehlt, und nie waehrend des Flashens */
	  unsigned long t0; unsigned c0; int c = 0; FORGET; EXPECT(jn_joined(&c) == 0 && !c && !jn_version()[0], "Router stumm: nicht verbunden, Version unbekannt"); c0 = jn_changes(); ver_text = "Version: " JN_NEWEST; net_state = 1; ver_asked = 0; now += 20000; for (i = 0; i < 9; i++) jn_poll(); EXPECT(!strcmp(jn_version(), JN_NEWEST) && !strcmp(jn_version_text(), JN_NEWEST " (aktuell)") && ver_asked == 1 && jn_joined(&c) == 1 && c == 15 && jn_changes() != c0, "Sensoren: %s, Kanal %d, %d-mal gefragt", jn_version_text(), c, ver_asked);
	  c0 = jn_changes(); o_ = uart_opens; for (i = 0; i < 600; i++) { now += 1000; jn_poll(); } EXPECT(uart_opens - o_ >= 9 && uart_opens - o_ <= 10 && jn_changes() == c0, "  dann einmal je Minute (%d in 10 min), ohne Aenderung keine Meldung", uart_opens - o_); net_state = 2; now += 61000; jn_poll(); EXPECT(jn_joined(&c) == 0 && !c && jn_changes() == c0 + 1, "  Netz verloren: gemeldet"); net_state = 1; now += 61000; jn_poll(); EXPECT(jn_joined(&c) == 1 && c == 15, "  und wieder da");
	  router = 0; for (i = 0; i < 3 && jn_joined(&c) == 1; i++) { now += 61000; jn_poll(); } EXPECT(i == 3 && jn_joined(&c) == 0, "  Router antwortet nicht mehr: nach drei Fragen nicht verbunden"); router = 1; now += 21000; jn_poll(); EXPECT(jn_joined(&c) == 1, "  antwortet wieder, nach 20 s bemerkt"); net_state = -1; jn_net(&ch); EXPECT(jn_joined(&c) == -1, "  Router-Firmware ohne diesen Befehl: unbekannt"); net_state = 1;
	  flash(img, n, 0, msg); EXPECT(jn_joined(&c) == -1 && !jn_version()[0] && !reboot_hold && !jn_empty(), "nach dem Flashen: neu fragen"); jn_busy = 1; t0 = now; ver_asked = 1; jn_poll(); EXPECT(now == t0 && jn_busy && ver_asked == 1, "Sensor stoert das Flashen nicht"); jn_busy = 0; now += 20000; jn_poll(); EXPECT(ver_asked == 2 && strstr(jn_version_text(), "aktuell"), "Sensor nach dem Flashen: %s", jn_version_text());
	  FORGET; router = 0; now += 20000; t0 = now; jn_poll(); EXPECT(now - t0 < 800 /* mit Neustart */ && !strcmp(jn_version_text(), NO) && !jn_busy, "Sensor ohne Antwort: %s nach %lu ms", jn_version_text(), now - t0); t0 = now; for (i = 0; i < 50; i++) jn_poll(); EXPECT(now == t0, "danach 20 s Ruhe"); router = 1; now += 20000; jn_poll(); EXPECT(strstr(jn_version_text(), "aktuell"), "dann klappt es: %s", jn_version_text());
	  /* leerer Chip: vom Loeschen bis zum gelungenen Flashen */
	  locked = 0; EXPECT(!jn_empty(), "Chip hat eine Firmware"); bad_write_at = 50; writes = 0; rc = flash(img, n, 0, msg); bad_write_at = -1; EXPECT(rc && jn_empty() && !reboot_hold && !jn_busy && !baud, "Flashen gescheitert: der Chip ist leer"); rc = jn_flash_begin(n, 0, msg, sizeof msg); EXPECT(!rc && reboot_hold && jn_busy && jn_empty(), "neuer Versuch: solange kein Neustart"); jn_flash_abort(); EXPECT(!reboot_hold && !jn_busy && !baud && jn_empty(), "  abgebrochen"); rc = flash(img, n, 0, msg); EXPECT(!rc && !jn_empty(), "  der naechste gelingt");
	  rc = flash(bad, 64, 0, msg); EXPECT(rc && !jn_empty(), "falsche Datei: der Chip behaelt seine Firmware"); locked = 1;
	  ver_text = NULL; net_state = -1; }
	/* Sendeleistung einstellen: der Router vergisst sie bei jedem Start, das Gateway sagt sie ihm wieder */
	{ int ch, d = 0, i, n0; unsigned c0; FORGET; ver_text = "Version: " JN_NEWEST; net_state = 1; jn_dbm = 10; jn_net(&ch); EXPECT(jn_power_can() && jn_power(&d) && d == 10 && !power_sent, "Router sendet mit %d dBm wie eingestellt: nichts zu tun", d);
	  c0 = jn_changes(); cfg.zb_dbm = -5; jn_net(&ch); EXPECT(jn_dbm == -5 && jn_power(&d) && d == -5 && power_sent == 1 && jn_changes() != c0 && ch == 15, "eingestellt auf %d dBm, Home Assistant erfaehrt es", d);
	  c0 = jn_changes(); for (i = 0; i < 5; i++) jn_net(&ch); EXPECT(power_sent == 1 && jn_changes() == c0, "  danach Ruhe");
	  now += 1000; jn_poll(); now += 1000; n0 = uart_opens; jn_poll(); EXPECT(uart_opens == n0, "  naechste Frage erst in einer Minute"); jn_power_set(3); jn_poll(); EXPECT(stored == 1 && cfg.zb_dbm == 3 && jn_dbm == 3 && jn_power(&d) && d == 3, "neuer Wert: gespeichert und sofort gesendet"); n0 = uart_opens; now += 1000; jn_poll(); EXPECT(uart_opens == n0, "  und nur einmal");
	  jn_power_set(-20); jn_busy = 1; jn_poll(); jn_busy = 0; EXPECT(jn_dbm == 3, "Chip gerade belegt"); jn_poll(); EXPECT(jn_dbm == -20, "  danach gleich nachgeholt");
	  for (i = 0; i < 3; i++) { net_state = i; jn_restart(msg, sizeof msg); EXPECT(jn_dbm == 10, "Neustart des Routers"); jn_net(&ch); EXPECT(jn_dbm == -20 && jn_power(&d) && d == -20, "  bekommt seinen Wert wieder, Netz %d", i); }
	  net_state = 1; n0 = 0; for (i = JN_DBM_MIN; i <= JN_DBM_MAX; i++) { cfg.zb_dbm = i; jn_net(&ch); n0 += jn_dbm == i && jn_power(&d) && d == i; } EXPECT(n0 == 43, "alle Werte von -32 bis +10 kommen an (%d)", n0);
	  cfg.zb_dbm = 0; jn_net(&ch); net_state = 2; jn_net(&ch); EXPECT(jn_power(&d) && d == 0, "Netz verloren: Leistung weiter bekannt"); flash(img, n, 0, msg); EXPECT(!jn_power(&d) && !jn_power_can(), "nach dem Flashen unbekannt"); net_state = 1; jn_net(&ch); EXPECT(jn_dbm == 0 && jn_power(&d) && d == 0, "  und gleich wieder eingestellt");
	  router = 0; jn_net(&ch); EXPECT(jn_power(&d), "einmal keine Antwort: Wert gilt noch"); jn_net(&ch); jn_net(&ch); EXPECT(!jn_power(&d), "  dreimal: nicht mehr"); router = 1;
	  FORGET; ver_text = "Version: 26.10.0.3"; jn_dbm = 10; n0 = power_sent; jn_net(&ch); EXPECT(jn_power(&d) && d == 10 && !jn_power_can() && power_sent == n0, "Router 26.10.0.3 meldet sie, laesst sie sich aber nicht einstellen");
	  jn_dbm = 99; cfg.zb_dbm = 10; ver_text = NULL; net_state = -1; }
	locked = 0;
	{ int ch, d = 0, i, n0, k; unsigned c0; /* ausgeschaltet: der Chip bleibt im Reset, dann funkt er nicht */ FORGET; ver_text = "Version: " JN_NEWEST; net_state = 1; jn_dbm = 10; cfg.zb_dbm = 4; now += 60000; jn_poll(); EXPECT(jn_joined(&ch) == 1 && jn_dbm == 4 && pins[1] == 1, "Zigbee-Chip laeuft und ist verbunden");
	  c0 = jn_changes(); k = resets; jn_set_on(0); EXPECT(!cfg.zb_on && on_stored == 1 && pins[1] == 0 && pins[0] == 1 && resets == k && !jn_busy, "ausschalten: Reset bleibt low"); EXPECT(jn_changes() != c0 && jn_joined(&ch) == -1 && !ch && jn_quiet() == -1 && !jn_power(&d) && !jn_power_can() && !jn_version()[0] && !strcmp(jn_version_text(), "ausgeschaltet"), "  keine Angaben mehr, Version: %s", jn_version_text());
	  c0 = jn_changes(); n0 = uart_opens; for (i = 0; i < 600; i++) { now += 1000; jn_poll(); } EXPECT(uart_opens == n0 && !strcmp(jn_net(&ch), "off") && !ch && uart_opens == n0 && jn_changes() == c0, "  zehn Minuten lang fragt ihn niemand"); jn_set_on(0); EXPECT(pins[1] == 0 && resets == k && jn_changes() == c0, "  noch einmal ausschalten: nichts zu tun");
	  i = jn_info(msg, sizeof msg) < 0 && strstr(msg, "ausgeschaltet") != 0; msg[0] = 0; i += jn_pair(msg, sizeof msg) < 0 && strstr(msg, "ausgeschaltet") != 0; msg[0] = 0; i += jn_restart(msg, sizeof msg) < 0 && strstr(msg, "ausgeschaltet") != 0; msg[0] = 0; i += jn_flash_begin(n, 1, msg, sizeof msg) < 0 && strstr(msg, "ausgeschaltet") != 0; EXPECT(i == 4 && pins[1] == 0 && resets == k && !jn_busy && !reboot_hold, "  Chip-Info, Kopplung, Neustart und Flashen lehnen ab: %s", msg); { static char o[4000]; jn_diag(o, sizeof o); EXPECT(strstr(o, "[Zigbee-Chip]\nausgeschaltet\n"), "  steht in der Diagnose"); }
	  jn_set_on(1); EXPECT(cfg.zb_on && on_stored == 3 && pins[1] == 1 && pins[0] == 1 && !in_bl && resets == k + 1 && !jn_busy, "einschalten: normaler Start"); now += 1000; jn_poll(); EXPECT(jn_joined(&ch) == 1 && ch == 15 && !strcmp(jn_version(), JN_NEWEST) && jn_dbm == 4, "  sofort gefragt: wieder verbunden, mit der eingestellten Sendeleistung");
	  jn_busy = 1; jn_set_on(0); EXPECT(pins[1] == 1 && jn_busy, "gerade belegt: er laeuft weiter"); jn_busy = 0; jn_set_on(1); k = resets; EXPECT(pins[1] == 1, "  wieder ein, bevor es so weit war");
	  rc = jn_flash_begin(n, 0, msg, sizeof msg); jn_flash_data(img, 5000, msg, sizeof msg); jn_set_on(0); EXPECT(!rc && in_bl && jn_busy && reboot_hold, "waehrend des Flashens ausgeschaltet: es geht weiter"); rc = jn_flash_data(img + 5000, n - 5000, msg, sizeof msg); if (!rc) rc = jn_flash_end(msg, sizeof msg); EXPECT(!rc && !memcmp(jf, img + 4, n - 4) && pins[1] == 0 && !jn_busy && !reboot_hold && !jn_empty(), "  erst danach bleibt er aus: %s", msg);
	  jn_set_on(1); jn_flash_begin(n, 0, msg, sizeof msg); jn_flash_data(img, 64, msg, sizeof msg); jn_set_on(0); jn_flash_abort(); EXPECT(pins[1] == 0 && !jn_busy, "  ebenso nach einem Abbruch"); jn_set_on(1); flash(img, n, 0, msg); EXPECT(pins[1] == 1 && !jn_empty(), "  und wieder ein");
	  cfg.zb_on = 0; k = resets; jn_init(); EXPECT(pins[1] == 0 && pins[0] == 1 && resets == k && !strcmp(jn_net(&ch), "off"), "Neustart des Gateways: der Chip bleibt von Anfang an aus"); jn_set_on(1); jn_dbm = 99; cfg.zb_dbm = 10; ver_text = NULL; net_state = -1; }
	{ int ch, i, k, miss = 0; static char o[4000]; /* der Router bleibt nach dem Einschalten stumm: das Gateway startet ihn selbst neu */
#define RUN(s) for (i = 0; i < (s) && jn_joined(&ch) != 1; i++) { now += 1000; jn_poll(); }
#define FRESH (jn_set_on(0), jn_set_on(1)) /* wie nach dem Einschalten */
	  ver_text = "Version: " JN_NEWEST; net_state = 1; hangs = 1; FRESH; k = resets; EXPECT(hung, "Router haengt beim Start"); RUN(60); EXPECT(jn_joined(&ch) == 1 && resets == k + 1 && i >= 15 && i <= 25 && !jn_busy && !baud && !in_bl, "  nach %d s von selbst neu gestartet und verbunden", i);
	  jn_diag(o, sizeof o); EXPECT(strstr(o, " mal neu gestartet, weil keine Antwort kam\n") && strstr(o, "erste Antwort nach "), "  steht in der Diagnose: %s", strstr(o, "erste"));
	  FRESH; in_bl = 1; k = resets; EXPECT(!strcmp(jn_net(&ch), "none") && jn_reviving(), "Chip wartet im Programmiermodus: Neustart angekuendigt"); RUN(60); EXPECT(jn_joined(&ch) == 1 && resets == k + 1 && i <= 25 && !jn_reviving(), "  nach %d s neu gestartet", i); jn_diag(o, sizeof o); EXPECT(strstr(o, "weil keine Antwort kam, zuletzt im Programmiermodus\n"), "  auch das steht in der Diagnose");
	  hangs = 3; FRESH; k = resets; RUN(300); EXPECT(jn_joined(&ch) == 1 && resets == k + 3 && i > 100 && i < 150, "erst der dritte Neustart hilft, nach %d s", i);
	  k = resets; for (i = 0; i < 3600; i++) { now += 1000; router = i % 70 >= 15; rc = uart_opens; jn_poll(); miss += !router && uart_opens != rc; router = 1; if (i % 600 == 599) EXPECT(jn_joined(&ch) == 1, "  %d Fragen einzeln verloren: bleibt verbunden", miss); } EXPECT(resets == k && miss > 5, "  und kein Neustart");
	  router = 0; k = resets; for (i = 0; i < 3600; i++) { now += 1000; jn_poll(); } EXPECT(resets == k + 3 && !jn_reviving() && jn_joined(&ch) == 0, "antwortet nie: nach drei Versuchen ist Schluss"); EXPECT(!jn_restart(msg, sizeof msg) && jn_reviving(), "  von Hand neu gestartet: wieder drei Versuche"); router = 1; RUN(30); EXPECT(jn_joined(&ch) == 1 && !jn_reviving(), "  antwortet wieder");
	  bad_write_at = writes + 3; rc = flash(img, n, 0, msg); bad_write_at = -1; router = 0; k = resets; for (i = 0; i < 600; i++) { now += 1000; jn_poll(); } EXPECT(rc && jn_empty() && resets == k && !jn_reviving(), "leerer Chip: kein Neustart"); router = 1; rc = flash(img, n, 0, msg); EXPECT(!rc && !jn_empty(), "  wieder geflasht"); k = resets; RUN(30); EXPECT(jn_joined(&ch) == 1 && resets == k, "  und verbunden");
	  ver_text = NULL; net_state = -1; }
	lost_id = 2; rc = jn_info(msg, sizeof msg); EXPECT(rc == 0 && !in_bl, "Chip antwortet erst beim dritten Start: %s", msg);
	lost_id = 9; rc = jn_info(msg, sizeof msg); lost_id = 0; EXPECT(rc < 0 && strstr(msg, "keine Antwort") && !in_bl && !jn_busy, "Chip stumm: %s", msg);
	{ static char d[1500]; int l = jn_diag(d, sizeof d); EXPECT(l > 100 && l < 1400 && strstr(d, "keine Antwort"), "Diagnose (%d Zeichen):\n%s", l, d); l = jn_diag(d, 200); EXPECT(l < 200 && !d[l], "Diagnose passt in kleinen Puffer"); }
	printf("%s\n", fails ? "FEHLER" : "ALLE JN5169-TESTS OK");
	return fails != 0; }
