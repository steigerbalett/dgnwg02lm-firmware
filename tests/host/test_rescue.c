/* Taste beim Einschalten, Absturzanzeige: echte rescue.c auf einer nachgebauten Uhr. */
#include <stdio.h>
#include <string.h>
#include "../../app/src/rescue.c"
struct dgw_cfg cfg = { .confirmed = 1 }; volatile int rebooting;
static unsigned long now, press_from, press_to; static int idle = 1, mode, switched, seen; static unsigned long switched_at;
static struct { char k[16], v[16]; } P[8];
unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t; }
int psm_get_single(const char *m, const char *k, char *o, unsigned l) { for (int i = 0; i < 8; i++) if (!strcmp(P[i].k, k)) { snprintf(o, l, "%s", P[i].v); return 0; } o[0] = 0; return -1; }
int psm_set_single(const char *m, const char *k, const char *v) { for (int i = 0; i < 8; i++) if (!P[i].k[0] || !strcmp(P[i].k, k)) { snprintf(P[i].k, 16, "%s", k); snprintf(P[i].v, 16, "%s", v); return 0; } return -1; }
static const char *get(const char *k) { static char b[16]; b[0] = 0; psm_get_single("dgw", k, b, sizeof(b)); return b; }
void led_status(int m) { mode = m; seen |= 1 << m; }
int button_level(void) { return now >= press_from && now < press_to ? !idle : idle; }
int fw_switch_to_other(char *m, int l) { switched++; switched_at = now; snprintf(m, l, "umgeschaltet"); return 0; }
static int boot(unsigned long hold) { now = 1000; press_from = 0; press_to = 1000 + hold; switched = seen = 0; return button_other_bank(); }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
int main(void) {
	char b[200];
	EXPECT(!boot(5000) && !switched && now == 1000, "Ruhepegel noch unbekannt: normaler Start");
	press_from = 10000; press_to = 25000; for (now = 0; now < 80000; now += 20) button_learn(button_level(), now);
	EXPECT(!get("btn_idle")[0], "nach einem Druck beginnt das Lernen von vorn");
	for (; now < 90000; now += 20) button_learn(button_level(), now);
	EXPECT(!strcmp(get("btn_idle"), "1"), "Ruhepegel nach einer Minute gelernt");
	EXPECT(!boot(0) && now == 1000 && !seen, "nicht gedrueckt: keine Wartezeit");
	EXPECT(!boot(2500) && !switched, "kurz gedrueckt: normaler Start");
	EXPECT(boot(6000) && switched == 1 && switched_at >= 7000 && (seen & 0x30) == 0x30, "lange gedrueckt: Wechsel erst nach dem Loslassen");
	EXPECT(!get("rollback")[0], "bestaetigte Firmware: Rueckfall unveraendert");
	cfg.confirmed = 0; boot(6000); EXPECT(!strcmp(get("rollback"), "1") && !strcmp(get("bootcnt"), "0"), "unbestaetigt: kein Wechsel von selbst zurueck");
	EXPECT(!boot(1000000) && !switched && now < 36000, "klemmende Taste: normaler Start nach 33 s");
	idle = 0; EXPECT(!boot(0) && !switched, "falsch gelernter Pegel: kein Wechsel");
	crash_init(); EXPECT(crash_diag(b, sizeof(b)) == (int)strlen(b) && !strcmp(b, "Letzter Start: Strom eingeschaltet\n"), "%.*s", (int)strlen(b) - 1, b);
	crash_init(); EXPECT(!strcmp(start_reason(), "unerwartet, Watchdog oder Reset"), "Neustart ohne Ankuendigung: %s", start_reason());
	crash = (struct crash){ CRASH_MAGIC, 0x1f0247a0, 0x1f007f9b, 0x8200, 8 }; crash_init();
	EXPECT(crash_diag(b, sizeof(b)) == (int)strlen(b) && strstr(b, "Absturz") && strstr(b, "PC 0x1f0247a0") && strstr(b, "Adresse 0x8"), "%s", b);
	EXPECT(crash_diag(b, 40) == 39 && crash_diag(b, 20) == 19, "passt in einen kleinen Puffer"); crash_init(); EXPECT(!strstr((crash_diag(b, sizeof(b)), b), "Absturz"), "Absturz wird nur einmal gemeldet");
	for (int w = 0; w <= ALIVE_N; w++) { crash_note(w); crash_init(); EXPECT(crash_diag(b, sizeof(b)) == (int)strlen(b) && strlen(start_reason()) > 8, "%.*s", (int)strlen(b) - 1, b); }
	for (int w = WHY_NONE; w < WHY_N; w++) { restart_note(w); crash_init(); crash_diag(b, sizeof(b)); EXPECT(strlen(start_reason()) > 7, "%.*s", (int)strlen(b) - 1, b); }
	restart_note(WHY_UPDATE); rebooting = 1; restart_note(WHY_CONFIG); rebooting = 0; crash_init(); EXPECT(!strcmp(start_reason(), "Firmware-Update"), "der erste Grund zaehlt");
	crash_note(77); crash_init(); start_reason(); restart_note(99); crash_init(); EXPECT(!strcmp(start_reason(), "Neustart"), "unbekannte Nummern schaden nicht");
	{	/* Ausgaben der Firmware, so legt mw320/src/log.c sie ab */
		static char o[LOG_SIZE + 16], all[5000]; int n = 0;
		EXPECT(!strcmp((log_text(o, sizeof(o)), o), "Keine Ausgaben gespeichert.\n"), "noch keine Ausgaben");
		log_keep_pc.magic = LOG_MAGIC;
		for (int i = 0; n < 4900; i++) {
			char s[40]; int k = sprintf(s, "%d [wlan] Zeile\n", i);
			for (int j = 0; j < k; j++) { if (log_keep_pc.pos >= 2 * LOG_SIZE) log_keep_pc.pos = LOG_SIZE; ((char *)log_keep_pc.text)[log_keep_pc.pos++ % LOG_SIZE] = s[j]; }
			memcpy(all + n, s, k); n += k;
			int l = log_text(o, sizeof(o)), w = n < LOG_SIZE ? n : LOG_SIZE;
			if (l != w || strlen(o) != l || memcmp(o, all + n - w, w)) { EXPECT(0, "Ausgaben nach %d Zeichen", n); break; }
		}
		EXPECT(n >= 4900, "die letzten Ausgaben, auch nach dem Ueberlauf");
		log_keep_pc.pos = 0x12345678; EXPECT(log_text(o, sizeof(o)) == 28, "unsinniger Stand wird abgelehnt");
		log_keep_pc.pos = 3; ((char *)log_keep_pc.text)[1] = 7; log_text(o, sizeof(o)); EXPECT(o[1] == '?' && !o[3], "Steuerzeichen werden ersetzt");
	}
	printf(fails ? "%d FEHLER\n" : "ALLE TESTS OK\n", fails); return fails != 0;
}
