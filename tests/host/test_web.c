#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define reboot_later test_reboot_later
#include "../../app/src/web.c"
int wlan_list_json(char *o, int n) { return 0; } int wlan_try(const char *s, const char *k, int t) { return 0; }	/* Einrichtungs-WLAN: mw320/tests */
/* mock socket: request bytes delivered in random small pieces */
static const char *rq; static int rq_len, rq_pos; static char outb[700000]; static int out_len;
static int drip; static unsigned long now; int lwip_recv(int fd, void *b, int n, int f) { if (drip) { now += drip; n = 1; } if (rq_pos >= rq_len) return 0; int c = 1 + rand() % 700; if (c > n) c = n; if (c > rq_len - rq_pos) c = rq_len - rq_pos; memcpy(b, rq + rq_pos, c); rq_pos += c; return c; }
int lwip_send(int fd, const void *b, int n, int f) { memcpy(outb + out_len, b, n); out_len += n; return n; }
int lwip_socket(int a, int b, int c) { return 3; } int lwip_setsockopt(int fd, int l, int o, const void *v, int n) { return 0; }
int lwip_bind(int fd, struct sockaddr *a, int n) { return 0; } int lwip_listen(int fd, int n) { return 0; }
static int next_fd = -1, closed; int lwip_accept(int fd, struct sockaddr *a, socklen_t *l) { return next_fd; } int lwip_close(int fd) { closed |= 1 << fd; return 0; }
static fd_set sel; static int sel_n; int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t) { *r = sel; return sel_n; }
/* stubs of the other modules */
#include "stubs_alive.h"
struct dgw_cfg cfg; volatile int lux_value = 42; volatile int jn_busy;
static unsigned long now = 123456, slept; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { slept += t; } void pm_reboot_soc(void) {}
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
#include "led_fx.h"
#include "stubs_guard.h"
struct led_state led_state; int led_applied, rebooted, saved;
void led_apply(void) { led_applied++; } void led_status(int m) {} void cfg_save(void) { saved++; }
int mqtt_connected(void) { return 1; } void ha_state_changed(void) {} int api_clients(void) { return 0; } int api_encrypted(void) { return 0; } static int keep_key; void api_forget_key(void) { if (!keep_key) cfg.api_key_set = 0; } int stream_state(void) { return 0; } const char *stream_last(void) { return "Fehler: \"x\""; } int stream_diag(char *o, int l) { return snprintf(o, l, "[Netzton]\n"); } static char psm_last[200]; static int tones_del; int psm_set_single(const char *m, const char *k, const char *v) { sprintf(psm_last + strlen(psm_last), "%s.%s=%s ", m, k, v); return 0; } static int forgot; void mqtt_forget(void) { forgot++; }
int siren_active(void) { return 0; } int audio_result(void) { return 1; } int audio_rate(void) { return 44100; } int crash_diag(char *o, int l) { return 0; } int log_text(char *o, int l) { return snprintf(o, l, "Keine Ausgaben gespeichert.\n"); } int audio_diag(char *o, int l) { return snprintf(o, l, "[Ton]\n"); } int jn_diag(char *o, int l) { return snprintf(o, l, "[Zigbee-Chip]\n"); } char siren_tone[40]; int siren_sec;
void siren_start(const char *t, int s, int v) { strcpy(siren_tone, t); siren_sec = s; } void siren_stop(void) {}
void test_reboot_later(int ms) { rebooted = ms; }
void fw_bank_info(char *o, int l) { snprintf(o, l, "aktiv 0xa000 (Gen 13)"); }
static int no_time; uint32_t clock_now(void) { return no_time ? 0 : 1; } int clock_local(uint32_t t, struct clock *c) { *c = (struct clock){ 2026, 1, 5, 1, 7, 3, 9 }; return t ? 0 : -1; } static int no_adc; int luxtest_json(char *o, int l) { return no_adc ? -1 : snprintf(o, l, "{\"ok\":1,\"gain\":[]}"); } int snd_slots(void) { return 7; }
int fw_switch_to_other(char *m, int l) { snprintf(m, l, "umgeschaltet"); return 0; }
static long ota_tot, ota_got; static uint32_t ota_sum;
int ota_begin(uint32_t t, char *m, int l) { ota_tot = t; ota_got = 0; ota_sum = 0; return 0; }
int ota_data(const uint8_t *d, uint32_t n, char *m, int l) { for (uint32_t i = 0; i < n; i++) ota_sum = ota_sum * 31 + d[i]; ota_got += n; return 0; }
int ota_end(char *m, int l) { snprintf(m, l, "ota %ld/%ld", ota_got, ota_tot); return ota_got == ota_tot ? 0 : -1; }
void ota_abort(void) {}
static int jn_ee; static long jn_got;
int jn_flash_begin(uint32_t t, int ee, char *m, int l) { jn_ee = ee; jn_got = 0; return 0; }
int jn_flash_data(const uint8_t *d, uint32_t n, char *m, int l) { jn_got += n; return 0; }
int jn_flash_end(char *m, int l) { snprintf(m, l, "jn ok %ld", jn_got); return 0; }
void jn_flash_abort(void) {}
int jn_info(char *o, int l) { snprintf(o, l, "Chip-ID 0x1000b686"); return 0; }
static int dbm = 99; const char *jn_net(int *c) { *c = 15; return "joined"; } int jn_power(int *d) { *d = dbm; return dbm < 99; } int jn_power_can(void) { return dbm < 10; } static int power_set = 99, renames; void jn_power_set(int d) { power_set = d; } void ha_name_changed(void) { renames++; } const char *jn_version_text(void) { return "26.10.0.1, neuer ist 26.10.0.2"; } static int polls; void jn_poll(void) { polls++; } int jn_pair(char *m, int l) { snprintf(m, l, "sucht"); return 0; } int jn_restart(char *m, int l) { snprintf(m, l, "neu"); return 0; }
int httpd_send_response(void *r, const char *a, const char *b, int c, const char *d) { return 0; }
void wm_wlan_set_httpd_handlers(void *h, int n) {}
int fails;
static int req(const char *r, int len) { struct req q; memset(&q, 0, sizeof(q)); rq = r; rq_len = len ? len : strlen(r); rq_pos = 0; out_len = 0; q.fd = 3; q.start = now;
	int rc = read_request(&q); if (rc > 0) send_msg(3, rc, 0, "Fehler in der Anfrage"); else if (rc == 0) handle(&q); outb[out_len] = 0; return atoi(outb + 9); }
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
/* own tones: only what web.c needs, test_snd.c checks the original */
struct own_tone own_tones[SND_SLOTS]; int snd_max_samples(void) { return 915456; } static char snd_name[80]; static long snd_got, snd_tot; static uint32_t snd_sum; static int snd_aborts, snd_del = -1, tones_pub;
const struct tone siren_tones[TONES] = { { "alarm", "Alarm" }, { "fire", "Feuer" }, { "sweep", "Sirene" }, { "clock", "Wecker" }, { "dog", "Bellender Hund" }, { "doorbell", "Schnelle Sirene" }, { "a", "Schnelle Sirene" }, { "b", "Schnelle Sirene" }, { "c", "Schnelle Sirene" }, { "d", "Schnelle Sirene" }, { "e", "Schnelle Sirene" }, { "f", "Schnelle Sirene" }, { "g", "Schnelle Sirene" }, { "h", "Schnelle Sirene" } };
int siren_find(const char *s) { return !strcmp(s, "alarm") || !strcmp(s, "fire") || !strcmp(s, "T\303\274r & Tor") ? 0 : -1; }
int snd_begin(uint32_t t, const char *n, char *m, int l) { strcpy(snd_name, n); snd_tot = t; snd_got = 0; snd_sum = 0; if (!*n) { snprintf(m, l, "Name fehlt"); return -1; } return 0; }
int snd_data(const uint8_t *d, uint32_t n, char *m, int l) { for (uint32_t i = 0; i < n; i++) snd_sum = snd_sum * 31 + d[i]; snd_got += n; return 0; }
int snd_end(char *m, int l) { snprintf(m, l, "Ton gespeichert"); return snd_got == snd_tot ? 0 : -1; } void snd_abort(void) { snd_aborts++; } int snd_delete(int s) { tones_del++; snd_del = s; return s == 3 ? 0 : -1; } void ha_tones_changed(void) { tones_pub++; }
int wlan_get_mac_address(uint8_t *m) { memcpy(m, "\x04\xcf\x8c\xa1\xb2\xc3", 6); return 0; }
int main(void) {
	int c; srand(2);
	cfg.mqtt_port = 1883; cfg.volume = 60; cfg.led_order = 1; strcpy(cfg.mqtt_host, "ha\"x");
	c = req("GET / HTTP/1.1\r\nHost: x\r\n\r\n", 0);
	{ const char *b = strstr(outb, "\r\n\r\n") + 4; EXPECT(c == 200 && strstr(outb, "text/html; charset=utf-8\r\nContent-Encoding: gzip\r\n") && !memcmp(b, "\x1f\x8b\x08", 3) && out_len - (b - outb) == sizeof(page) && atoi(strstr(outb, "Length: ") + 8) == sizeof(page), "GET / -> 200 Seite, gepackt (%d Bytes)", out_len); }
	c = req("GET /status HTTP/1.1\r\n\r\n", 0);
	EXPECT(c == 200 && strstr(outb, "\"mqtt_host\":\"ha\\\"x\"") && strstr(outb, "\"lux\":42") && !strstr(outb, "mqtt_pass\":\""), "GET /status JSON, Anfuehrungszeichen escaped, kein Passwort: %s", strstr(outb, "\r\n\r\n") + 4);
	c = req("POST /reboot HTTP/1.1\r\nContent-Length: 0\r\n\r\n", 0);
	EXPECT(c == 403 && !rebooted, "POST ohne X-DGW -> 403");
	c = req("POST /reboot HTTP/1.1\r\nx-dgw: 1\r\nContent-Length: 0\r\n\r\n", 0);
	EXPECT(c == 200 && rebooted, "POST /reboot mit X-DGW -> 200");
	const char *form = "mqtt_host=192.168.1.10&mqtt_port=1884&mqtt_user=ha&mqtt_pass=p%26w+1&web_pass=geheim&led_order=0&volume=80";
	char r[1024]; snprintf(r, sizeof r, "POST /config HTTP/1.1\r\nX-DGW: 1\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: %zu\r\n\r\n%s", strlen(form), form);
	rebooted = 0; c = req(r, 0);
	EXPECT(c == 200 && !strcmp(cfg.mqtt_host, "192.168.1.10") && cfg.mqtt_port == 1884 && !strcmp(cfg.mqtt_pass, "p&w 1") && !strcmp(cfg.web_pass, "geheim") && cfg.led_order == 1 && cfg.volume == 80 && rebooted && saved, "POST /config uebernimmt Werte, Neustart wegen MQTT");
	EXPECT(!cfg.ha_direct && !forgot, "bleibt bei MQTT");
	for (int d = 1; d >= 0; d--) { rebooted = 0; char q[200]; snprintf(q, sizeof q, "POST /config HTTP/1.1\r\nX-DGW: 1\r\nAuthorization: Basic YWRtaW46Z2VoZWlt\r\nContent-Length: 11\r\n\r\nha_direct=%d", d); c = req(q, 0); EXPECT(c == 200 && cfg.ha_direct == d && forgot == 1 && rebooted, "Umstellen auf %s: Neustart, MQTT einmal aufgeraeumt", d ? "direkt" : "MQTT"); }
	c = req("GET /status HTTP/1.1\r\n\r\n", 0);
	EXPECT(c == 401 && strstr(outb, "WWW-Authenticate"), "mit Web-Passwort: ohne Anmeldung -> 401");
	/* "admin:geheim" = YWRtaW46Z2VoZWlt, "x:falsch" = eDpmYWxzY2g= */
	c = req("GET /status HTTP/1.1\r\nAuthorization: Basic YWRtaW46Z2VoZWlt\r\n\r\n", 0);
	EXPECT(c == 200, "richtiges Passwort -> 200");
	c = req("GET /status HTTP/1.1\r\nAuthorization: Basic eDpmYWxzY2g=\r\n\r\n", 0);
	EXPECT(c == 401 && slept == 500, "falsches Passwort -> 401, mit einer halben Sekunde Bedenkzeit");
	c = req("GET /status HTTP/1.1\r\nAuthorization: Basic YWRtaW46Z2VoZWl0\r\n\r\n", 0);
	EXPECT(c == 401, "Passwort mit gleichem Anfang -> 401");
	cfg.web_pass[0] = 0;
	/* andere Namen in der Adresszeile (DNS-Rebinding) */
	strcpy(dev_id, "a1b2c3"); host_step();
	{ const char *ok[] = { "192.168.1.50", "", "gateway", "DGNWG02LM-B2C3", "dgnwg02lm-b2c3.fritz.box", "dgnwg02lm-b2c3.local:80", "dgw-a1b2c3.example", "Wohnzimmer.Fritz.Box:80" }, *no[] = { "notlocal.example", "x.local.example:80", "dgnwg02lm-b2c.example", "dgnwg02lm-b2c33.example", "fritz.box.example", "dgw-a1b2c4.example", ".example", "x.192.168.1.50" }; int bad = 0; char q[200];
	  for (int k = 0; k < 16; k++) { snprintf(q, sizeof(q), "GET /status HTTP/1.1\r\nHost: %s\r\n\r\n", k < 8 ? ok[k] : no[k - 8]); c = req(q, 0); if (c != (k < 8 ? 200 : 403) && ++bad) printf("  %s -> %d\n", k < 8 ? ok[k] : no[k - 8], c); }
	  EXPECT(!bad, "ohne Web-Passwort nur ueber IP-Adresse und eigene Namen"); strcpy(cfg.web_pass, "geheim"); c = req("GET /status HTTP/1.1\r\nHost: gw.example.org\r\nAuthorization: Basic YWRtaW46Z2VoZWlt\r\n\r\n", 0); EXPECT(c == 200, "mit Web-Passwort unter jedem Namen"); cfg.web_pass[0] = 0; }
	/* OTA upload with 100 kB binary body, part of it already in the header packet */
	static char big[120000]; int hl; uint32_t sum = 0;
	hl = sprintf(big, "POST /tone?name=T%%C3%%BCr%%20%%26%%20Tor HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 90000\r\n\r\n");
	for (int i = 0; i < 90000; i++) { big[hl + i] = (char)(i * 11 + (i >> 7)); sum = sum * 31 + (uint8_t)big[hl + i]; }
	rebooted = 0; c = req(big, hl + 90000); EXPECT(c == 200 && snd_got == 90000 && snd_sum == sum && !strcmp(snd_name, "T\303\274r & Tor") && !rebooted && tones_pub == 1, "eigener Ton: 90000 Bytes, Name %s, kein Neustart, HA erfaehrt es", snd_name);
	c = req(big, hl + 5000); EXPECT(c == 400 && snd_aborts == 1 && tones_pub == 1, "Ton-Upload abgebrochen -> 400");
	c = req("POST /tone HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 10\r\n\r\n0123456789", 0); EXPECT(c == 400 && strstr(outb, "Name fehlt"), "Ton ohne Namen -> 400");
	c = req("POST /tone/delete?slot=3 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && snd_del == 3 && tones_pub == 2, "Ton loeschen");
	snd_del = -1; c = req("POST /tone/delete?slot= HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400 && snd_del == -1, "Loeschen ohne Nummer -> 400"); c = req("POST /tone/delete?slot=3 HTTP/1.1\r\n\r\n", 0); EXPECT(c == 403 && snd_del == -1, "Loeschen ohne X-DGW -> 403");
	for (int i = 0; i < SND_SLOTS; i++) { own_tones[i].samples = 915456; memset(own_tones[i].name, 'x', 23); }
	c = req("GET /tones HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(outb + out_len - 3, "}]}") && strstr(outb, "\"max\":915456") && out_len < (int)sizeof(js) - 100, "Tonliste voll belegt passt (%d Bytes)", out_len);
	hl = sprintf(big, "POST /ota HTTP/1.1\r\nX-DGW: 1\r\nContent-Type: application/octet-stream\r\nContent-Length: 100000\r\n\r\n");
	sum = 0; for (int i = 0; i < 100000; i++) { big[hl + i] = (char)(i * 7 + (i >> 8)); sum = sum * 31 + (uint8_t)big[hl + i]; }
	for (int k = 0; k < 5; k++) { rebooted = 0; c = req(big, hl + 100000);
		EXPECT(c == 200 && ota_got == 100000 && ota_sum == sum && rebooted, "POST /ota 100000 Bytes Durchlauf %d, Pruefsumme gleich", k); }
	c = req(big, hl + 50000);
	EXPECT(c == 400 && strstr(outb, "abgebrochen"), "abgebrochener Upload -> 400 (%s)", strstr(outb, "{"));
	hl = sprintf(big, "POST /jn5169?eeprom=1 HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 3000\r\n\r\n");
	c = req(big, hl + 3000);
	EXPECT(c == 200 && jn_ee == 1 && jn_got == 3000, "POST /jn5169?eeprom=1 -> EEPROM-Flag, 3000 Bytes");
	/* ein Byte je Sekunde: die anderen warten hoechstens 15 s */
	{ unsigned long t = now; drip = 1000; outb[0] = 0; c = req("GET /status HTTP/1.1\r\nX-Lang: aaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n\r\n", 0); EXPECT(!out_len && now - t == 15000, "Anfrage tropft herein: Ende nach %lu s", (now - t) / 1000);
	  t = now; drip = 100; int s = saved; const char *b = "volume=11&x=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; snprintf(big, 400, "POST /config HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: %zu\r\n\r\n%s", strlen(b), b); c = req(big, 0); EXPECT(c == 400 && saved == s && now - t == 15000, "Formular tropft herein: ebenso, nichts gespeichert");
	  t = now; drip = 1000; hl = sprintf(big, "POST /ota HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 100000\r\n\r\n"); drip = 200; c = req(big, hl + 100000); EXPECT(c == 400 && now - t == 900000 && strstr(outb, "abgebrochen"), "Upload mit 5 Bytes je Sekunde: Ende nach %lu min", (now - t) / 60000); drip = 0; now = 123456; }
	c = req("POST /ota HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0);
	EXPECT(c == 411, "Upload ohne Content-Length -> 411");
	c = req("POST /test/siren?tone=fire&sec=5 HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 0\r\n\r\n", 0);
	EXPECT(c == 200 && !strcmp(siren_tone, "fire") && siren_sec == 5, "Sirene testen");
	c = req("POST /test/siren?tone=T%C3%BCr%20%26%20Tor HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(siren_tone, "T\303\274r & Tor") && siren_sec == TONE_ONCE, "eigenen Ton einmal abspielen");
	siren_tone[0] = 0; c = req("POST /test/siren?tone=weg HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 404 && !siren_tone[0], "unbekannter Ton -> 404");
	c = req("POST /test/led?r=255&g=0&b=10 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0);
	EXPECT(c == 200 && led_state.r == 255 && led_state.b == 10 && led_state.on, "LED testen");
	memset(big, 'A', 3000); memcpy(big, "GET /", 5); big[3000] = 0;
	c = req(big, 0);
	EXPECT(c == 431, "zu langer Header -> 431");
	c = req("POST /jn5169/backup HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 404, "Sicherung ist ausgebaut");
	strcpy(cfg.mqtt_pass, "MQGEHEIM"); c = req("GET /diag HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "[Ton]") && strstr(outb, "[Zigbee-Chip]") && !strstr(outb, "MQGEHEIM"), "Diagnose ohne Passwoerter");
	c = req("POST /jn5169/pair HTTP/1.1\r\n\r\n", 0); EXPECT(c == 403, "Kopplung ohne X-DGW -> 403");
	c = req("POST /jn5169/pair HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"ok\":1"), "Kopplung starten");
	c = req("GET /jn5169/net HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\r\n\r\n{\"net\":\"joined\",\"ch\":15,\"ver\":\"26.10.0.1, neuer ist 26.10.0.2\"}"), "Zigbee-Netz und Version abfragen");
	dbm = 10; c = req("GET /jn5169/net HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "neuer ist 26.10.0.2\",\"dbm\":10,\"can\":0}"), "  ab 26.10.0.3 auch die Sendeleistung"); dbm = -7; c = req("GET /jn5169/net HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"dbm\":-7,\"can\":1}"), "  ab 26.10.0.4 einstellbar"); dbm = 99;
	c = req("POST /test/led?r=0&g=0&b=0 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !led_state.on && led_state.r == 255, "LED aus behaelt die Farbe");
	c = req("POST /test/led?fx=pulse HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && led_state.on && led_state.fx == 4 && led_state.r == 255, "nur Effekt: Farbe bleibt, Licht an");
	c = req("POST /test/led?r=0&g=255&b=0 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && led_state.fx == 4 && led_state.g == 255 && !led_state.r, "nur Farbe: Effekt bleibt");
	c = req("POST /test/led?on=0 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !led_state.on && led_state.fx == 4 && led_state.g == 255, "aus: Farbe und Effekt bleiben");
	c = req("POST /test/led?rainbow=1 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && led_state.on && led_state.rainbow && led_state.fx == 4 && led_state.g == 255, "Regenbogen: Effekt bleibt"); c = req("POST /test/led?bri=90 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(led_state.rainbow && led_state.bri == 90, "Helligkeit laesst den Regenbogen an"); c = req("POST /test/led?r=0&g=255&b=0 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(!led_state.rainbow, "Farbwahl beendet den Regenbogen"); led_state.on = 0;
	c = req("POST /test/led?fx=disco HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400 && led_state.fx == 4 && !led_state.on, "unbekannter Effekt -> 400");
	c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"fx\":\"pulse\"") && strstr(outb, "\"hz\":44100"), "Status nennt Effekt und Tontakt");
	cfg.api_key_set = 1; memset(cfg.api_key, 0xab, 32);
	c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(strstr(outb, "\"key_set\":1") && !strstr(outb, "abab") && !strstr(outb, "q6ur"), "Status zeigt den Schluessel nicht, nur dass es einen gibt");
	keep_key = 1; c = req("POST /ha/forget-key HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 0\r\n\r\n", 0); EXPECT(c == 500, "Schluessel nicht geloescht: Fehler");
	keep_key = 0; c = req("POST /ha/forget-key HTTP/1.1\r\nContent-Length: 0\r\n\r\n", 0); EXPECT(c == 403 && cfg.api_key_set, "Schluessel loeschen ohne X-DGW geht nicht");
	c = req("POST /ha/forget-key HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 0\r\n\r\n", 0); EXPECT(c == 200 && !cfg.api_key_set, "Schluessel loeschen");
	memset(cfg.mqtt_host, '"', 63); memset(cfg.mqtt_user, 1, 63); c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && outb[out_len - 1] == '}' && strstr(outb, "\"volume\":"), "Status passt auch bei laengsten Werten (%d Bytes)", out_len);
	/* Nachtmodus, Warnung, Einrichtungs-WLAN, Update, Signal */
#define FORM(b) ({ static char q_[2048]; snprintf(q_, sizeof(q_), "POST /config HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: %zu\r\n\r\n%s", strlen(b), b); req(q_, 0); })
	strcpy(cfg.mqtt_host, "ha"); strcpy(cfg.mqtt_user, "u"); rebooted = 0; cfg.setup_auto = 1; tones_pub = 0;
	/* Passwoerter mit Sonderzeichen: ganz oder gar nicht */
	{ char b[600], p[64]; int s; const char *k[] = { "web_pass", "mqtt_pass", "mqtt_user", "mqtt_host" }; char *f[] = { cfg.web_pass, cfg.mqtt_pass, cfg.mqtt_user, cfg.mqtt_host };
	  for (int i = 0; i < 4; i++) { strcpy(cfg.web_pass, ""); int l = sprintf(b, "%s=", k[i]); for (int j = 0; j < 63; j++) l += sprintf(b + l, "%%%02X", (uint8_t)(p[j] = "\"\\&%+=/#\303\274"[j % 10])); p[63] = 0; c = FORM(b); EXPECT(c == 200 && !strcmp(f[i], p), "%s: 63 Sonderzeichen kommen ganz an", k[i]);
		strcpy(cfg.web_pass, ""); s = saved; char was[64]; strcpy(was, f[i]); strcat(b, "a&volume=7"); c = FORM(b); EXPECT(c == 400 && saved == s && !strcmp(f[i], was) && cfg.volume != 7 && strstr(outb, "63 Zeichen"), "%s: 64 Zeichen -> 400, nichts uebernommen", k[i]);
		sprintf(b, "%s=ab%%0Acd", k[i]); c = FORM(b); EXPECT(c == 400 && saved == s, "%s: Zeilenumbruch -> 400", k[i]); sprintf(b, "%s=ab%%00cd", k[i]); c = FORM(b); EXPECT(c == 400 && saved == s, "%s: Null-Byte -> 400", k[i]); }
	  c = FORM("hostname=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"); EXPECT(c == 400 && !cfg.hostname[0], "viel zu langer Hostname -> 400"); }
	strcpy(cfg.mqtt_host, "ha"); strcpy(cfg.mqtt_user, "u"); cfg.mqtt_pass[0] = cfg.web_pass[0] = 0; rebooted = 0;
	c = FORM("night=1&night_lx=25&night_led=0&night_vol=200"); EXPECT(c == 200 && cfg.night && cfg.night_lx == 25 && cfg.night_led == 0 && cfg.night_vol == 100 && !rebooted && !cfg.warn && cfg.setup_auto, "Nachtmodus gespeichert, Werte begrenzt, kein Neustart");
	c = FORM("warn=1&warn_wlan=1&warn_ha=600&warn_sec=0&warn_tone=fire"); EXPECT(c == 200 && cfg.warn && cfg.warn_wlan == 10 && cfg.warn_ha == 600 && !cfg.warn_sec && !strcmp(cfg.warn_tone, "fire") && cfg.night, "Warnung gespeichert");
	c = FORM("warn_tone=weg&warn=0&warn_wlan="); EXPECT(c == 200 && !cfg.warn && cfg.warn_wlan == 10 && !strcmp(cfg.warn_tone, "fire"), "unbekannter Ton und leeres Feld aendern nichts");
	host_step(); c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"hostname\":\"\"},\"host\":\"DGNWG02LM-B2C3\",\"host_def\":\"DGNWG02LM-B2C3\",\"rssi\""), "Hostname: Vorgabe mit dem Ende der MAC-Adresse");
	c = FORM("wk_on=1&wk_time=425&wk_days=62&wk_tone=fire&wk_vol=70&wk_light=20&wk_snooze=9"); EXPECT(c == 200 && !rebooted && wake_ch == 1 && cfg.wk_on && cfg.wk_time == 425 && cfg.wk_days == 62 && !strcmp(cfg.wk_tone, "fire") && cfg.wk_vol == 70 && cfg.wk_light == 20 && cfg.wk_snooze == 9, "Wecker gestellt");
	wake_st = 2; c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"wake\":2") && strstr(outb, "\"wk_on\":1,\"wk_time\":425,\"wk_days\":62,\"wk_vol\":70,\"wk_light\":20,\"wk_snooze\":9,\"wk_tone\":\"fire\"") && strstr(outb, "\"next\":\"2026-01-05 07:03\""), "  steht im Status, mit dem naechsten Termin"); wake_st = 0;
	c = FORM("wk_on=0&wk_time=9999&wk_days=255&wk_tone=weg&wk_light=-3"); EXPECT(c == 200 && !cfg.wk_on && cfg.wk_time == 1439 && cfg.wk_days == 127 && !strcmp(cfg.wk_tone, "fire") && !cfg.wk_light && cfg.wk_snooze == 9, "  unsinnige Werte werden begrenzt"); c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(!strstr(outb, "\"next\""), "  aus: kein Termin"); wake_ch = 0; c = FORM("volume=33"); EXPECT(!wake_ch, "  andere Einstellungen lassen ihn in Ruhe");
	c = FORM("ntp=fritz.box&tz=UTC0"); EXPECT(c == 200 && servers == 1 && !strcmp(cfg.ntp, "fritz.box") && !strcmp(cfg.tz, "UTC0") && !rebooted, "Zeitserver und Zeitzone"); c = FORM("ntp=fritz.box&tz=xyz&volume=12"); EXPECT(c == 400 && servers == 1 && cfg.volume == 33 && !strcmp(cfg.tz, "UTC0"), "  unlesbare Zeitzone -> 400, nichts uebernommen"); FORM("ntp=&tz=");
	c = req("POST /test/wake?on=1 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && wake_try_ == 1, "Wecker ausprobieren"); c = req("POST /test/wake?on=0 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !wake_try_, "  und beenden"); wake_try_ = -1; c = req("POST /test/wake?on=1 HTTP/1.1\r\n\r\n", 0); EXPECT(c == 403 && wake_try_ == -1, "  nicht von fremden Seiten");
	c = FORM("hostname=Flur-1&volume=33"); EXPECT(c == 200 && rebooted && cfg.volume == 33 && !strcmp(cfg.hostname, "Flur-1") && !strcmp(host_name(), "Flur-1"), "Hostname geaendert, Neustart"); rebooted = 0;
	c = FORM("hostname=Flur-1"); EXPECT(c == 200 && !rebooted, "gleicher Hostname: kein Neustart");
	c = FORM("hostname=K%C3%BCche&volume=44"); EXPECT(c == 400 && !rebooted && cfg.volume == 33 && !strcmp(cfg.hostname, "Flur-1"), "Umlaut im Hostnamen -> 400, nichts uebernommen"); c = FORM("hostname=123456789012345678901234567890123"); EXPECT(c == 400 && !rebooted, "33 Zeichen -> 400");
	cfg.zb_dbm = 10; c = FORM("zb_dbm=-5"); EXPECT(c == 200 && !rebooted && cfg.zb_dbm == -5 && power_set == -5, "Sendeleistung -5 dBm, ohne Neustart"); power_set = 99; c = FORM("volume=33"); EXPECT(c == 200 && power_set == 99, "  andere Einstellung: Chip in Ruhe gelassen"); c = FORM("zb_dbm=30"); EXPECT(c == 200 && cfg.zb_dbm == 10 && power_set == 10, "  30 wird +10"); c = FORM("zb_dbm=-99"); EXPECT(cfg.zb_dbm == -32, "  -99 wird -32"); c = FORM("zb_dbm="); EXPECT(c == 200 && cfg.zb_dbm == -32, "  leer: bleibt"); cfg.zb_dbm = 10;
	c = FORM("dev_name=Gateway+K%C3%BCche"); EXPECT(c == 200 && !rebooted && renames == 1 && !strcmp(cfg.dev_name, "Gateway K\303\274che") && !strcmp(dev_name(), cfg.dev_name), "Name mit Umlaut, ohne Neustart"); c = FORM("dev_name=Gateway+K%C3%BCche"); EXPECT(c == 200 && renames == 1, "  derselbe noch einmal: nichts zu tun"); c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"zb_dbm\":10,\"dev_name\":\"Gateway K\303\274che\",\"hostname\""), "  steht im Status");
	{ static const char *const no[] = { "dev_name=a%22b", "dev_name=a%5Cb", "dev_name=+x", "dev_name=%FF%FE", "dev_name=K%C3", "dev_name=a%0Ab", "dev_name=12345678901234567890123456789012345678901" }; for (int i = 0; i < 7; i++) { c = FORM(no[i]); EXPECT(c == 400 && renames == 1 && !strcmp(cfg.dev_name, "Gateway K\303\274che"), "  abgelehnt: %s", no[i]); } } c = FORM("dev_name=1234567890123456789012345678901234567890"); EXPECT(c == 200 && strlen(cfg.dev_name) == 40, "  40 Zeichen gehen"); c = FORM("dev_name="); EXPECT(c == 200 && !cfg.dev_name[0] && !strcmp(dev_name(), "Xiaomi Gateway 2") && renames == 3, "  leer: wieder Xiaomi Gateway 2");
	c = FORM("hostname="); EXPECT(c == 200 && rebooted && !cfg.hostname[0] && !strcmp(host_name(), "DGNWG02LM-B2C3"), "leer: wieder die Vorgabe"); rebooted = 0;
	c = FORM("setup_auto=0"); EXPECT(c == 200 && !cfg.setup_auto, "Einrichtungs-WLAN abschalten");
	c = req("POST /update/check HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400, "Update suchen ohne Adresse -> 400"); c = req("POST /update/install HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400, "installieren ohne Adresse -> 400");
	c = FORM("volume=11&upd_url=ftp%3A%2F%2Fha%2Fx"); EXPECT(c == 400 && !cfg.upd_url[0] && cfg.volume != 11, "falsche Update-Adresse -> 400, nichts uebernommen");
	c = FORM("upd_url=https%3A%2F%2Fha.local%3A8123%2Flocal%2Fdgw.bin"); EXPECT(c == 200 && !strcmp(cfg.upd_url, "https://ha.local:8123/local/dgw.bin") && !strcmp(upd_last, "new0") && tones_pub == 1 && !rebooted, "Update-Adresse gespeichert, Home Assistant liest die Liste neu");
	c = FORM("upd_url=http%3A%2F%2Fha%2Fx"); EXPECT(tones_pub == 1 && !strcmp(cfg.upd_url, "http://ha/x"), "nur andere Adresse: Liste bleibt");
	c = req("POST /update/install HTTP/1.1\r\n\r\n", 0); EXPECT(c == 403 && strcmp(upd_last, "inst0"), "installieren ohne X-DGW -> 403"); c = req("POST /update/install HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(upd_last, "inst0"), "installieren");
	upd_pct = -1; c = req("POST /update/install?what=zigbee HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400 && !strcmp(upd_last, "inst0"), "Zigbee installieren ohne Adresse -> 400"); c = FORM("upd_zb=file%3A%2F%2F%2Fx"); EXPECT(c == 400 && !cfg.upd_zb[0], "falsche Zigbee-Adresse -> 400"); tones_pub = 0; c = FORM("upd_zb=https%3A%2F%2Fha%3A8123%2Flocal%2Fzigbee.bin"); EXPECT(c == 200 && !strcmp(cfg.upd_zb, "https://ha:8123/local/zigbee.bin") && !strcmp(upd_last, "new1") && tones_pub == 1 && !strcmp(cfg.upd_url, "http://ha/x"), "Zigbee-Adresse gespeichert, das zweite Update kommt dazu");
	c = req("POST /update/check?what=zigbee HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(upd_last, "check1"), "Zigbee suchen"); c = req("POST /update/install?what=zigbee HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(upd_last, "inst1") && !upd_ee, "Zigbee installieren"); upd_pct = -1; c = req("POST /update/install?what=zigbee&eeprom=1 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && upd_ee, "  und das Zigbee-Netz loeschen"); c = req("POST /update/install HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400 && !strcmp(upd_last, "inst1"), "  waehrenddessen nicht das Gateway"); factory = 0; c = req("POST /factory HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 409 && !factory && !rebooted, "  und keine Werkseinstellungen"); upd_pct = -1;
	/* Taster und Abgleich des Lichtsensors */
	c = FORM("btn_stop=0&btn_light=1"); EXPECT(c == 200 && !cfg.btn_stop && cfg.btn_light && !rebooted, "Taster eingestellt"); c = FORM("btn_stop=1&btn_light=0"); EXPECT(cfg.btn_stop && !cfg.btn_light, "  und zurueck");
	lux_smooth = 400; cfg.night_lx = 20; c = FORM("lux_ref=100"); EXPECT(c == 200 && cfg.lux_raw == 400 && cfg.lux_ref == 100 && cfg.night_lx == 20 && lux_value == 100, "Abgleich: Rohwert 400 = 100 lx, die Nachtgrenze bleibt");
	{ static const int no[] = { -1, 9, LUX_LOW - 1, LUX_HIGH + 1, LUX_TOP }; int bad = 0; for (int i = 0; i < 5; i++) { lux_smooth = no[i]; c = FORM("lux_ref=5"); bad += c != 400 || cfg.lux_raw != 400; } EXPECT(!bad, "  kein Sensor, zu dunkel, zu hell -> 400"); }
	lux_smooth = 400; ring_lit = 1; c = FORM("lux_ref=5"); EXPECT(c == 400 && cfg.lux_ref == 100, "  Ring leuchtet -> 400"); c = FORM("lux_ref="); EXPECT(c == 200 && cfg.lux_raw == 400, "  leeres Feld aendert nichts");
	c = FORM("lux_ref=0"); EXPECT(c == 200 && !cfg.lux_raw && !cfg.lux_ref && lux_value == 400, "  entfernt"); c = FORM("night_lx=700&lux_raw=500&lux_ref=900"); EXPECT(c == 200 && cfg.lux_raw == 500 && cfg.lux_ref == 900 && cfg.night_lx == 700, "  aus einer Sicherung"); c = FORM("lux_raw=100&lux_ref=500"); EXPECT(c == 200 && !cfg.lux_raw && !cfg.lux_ref, "  aus einer alten, ausserhalb des Bereichs: kein Abgleich"); ring_lit = 0; c = FORM("lux_ref=999999999&night_lx=99999999"); EXPECT(cfg.lux_ref == LUX_REF && cfg.night_lx == LUX_REF, "  Werte begrenzt"); c = FORM("lux_ref=0&night_lx=10"); lux_smooth = lux_value = 42; cfg.night_lx = 25;
	/* Updates von GitHub */
	cfg.upd_url[0] = cfg.upd_git = tones_pub = 0; c = FORM("upd_git=1"); EXPECT(c == 200 && cfg.upd_git == 1 && !strcmp(upd_last, "new0") && tones_pub == 1 && !rebooted, "auf GitHub suchen: das Update erscheint in Home Assistant"); strcpy(upd_last, ""); c = FORM("upd_git=1&volume=50"); EXPECT(!upd_last[0] && tones_pub == 1, "  noch einmal: nichts Neues"); c = FORM("upd_url=http%3A%2F%2Fha%2Fx&upd_git=1"); EXPECT(!strcmp(upd_last, "new0") && tones_pub == 1, "  eigene Adresse statt dessen: neue Suche, die Entitaet bleibt"); strcpy(upd_last, ""); c = FORM("upd_git=0"); EXPECT(!upd_last[0] && !cfg.upd_git, "  mit eigener Adresse aendert der Haken nichts"); c = FORM("upd_url="); EXPECT(!strcmp(upd_last, "new0") && tones_pub == 2, "  beides aus: das Update verschwindet"); c = FORM("upd_url=http%3A%2F%2Fha%2Fx&upd_zb="); tones_pub = 0; strcpy(upd_last, ""); c = FORM("upd_git=1"); EXPECT(!strcmp(upd_last, "new1") && tones_pub == 1, "  auch der Zigbee-Chip ohne eigene Adresse"); c = FORM("upd_git=0"); EXPECT(!strcmp(upd_last, "new1") && tones_pub == 2, "  und wieder aus"); c = FORM("upd_zb=http%3A%2F%2Fha%2Fz");
	/* Werkseinstellungen */
	rebooted = forgot = why_note = tones_del = 0; strcpy(psm_last, ""); c = req("POST /factory HTTP/1.1\r\n\r\n", 0); EXPECT(c == 403 && !factory, "Werkseinstellungen ohne X-DGW -> 403"); cfg.ha_direct = 1; c = req("POST /factory HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && factory == 1 && rebooted && !forgot && why_note == WHY_FACTORY && !psm_last[0] && !tones_del, "Werkseinstellungen: WLAN und Toene bleiben"); cfg.ha_direct = 0; c = req("POST /factory?tones=1&wlan=1 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && factory == 2 && forgot == 1 && tones_del == SND_SLOTS && !strcmp(psm_last, "network.configured=0 network.ssid= network.passphrase= dgw.setup_tmp=0 "), "  mit allem: %s", psm_last); rebooted = 0;
	c = req("POST /test/signal?color=gr%C3%BCn&fx=SOS&sec=5&bri=40 HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && !strcmp(sig_color, "gr\303\274n") && !strcmp(sig_fx, "SOS") && sig_sec == 5 && sig_bri == 40, "Lichtsignal"); c = req("POST /test/signal?color=quark HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 400, "unbekannte Farbe -> 400");
	c = req("POST /test/lux HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"gain\":[]"), "Lux-Messreihe"); no_adc = 1; c = req("POST /test/lux HTTP/1.1\r\nX-DGW: 1\r\n\r\n", 0); EXPECT(c == 500, "  ohne Sensor -> 500");
	c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "\"time\":\"2026-01-05 07:03\""), "Uhrzeit im Status"); no_time = 1; c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && !strstr(outb, "\"time\""), "  fehlt, solange sie unbekannt ist");
	memset(cfg.mqtt_host, '"', 63); memset(cfg.mqtt_user, 1, 63); memset(cfg.upd_url, '"', 127); memset(cfg.upd_zb, '"', 127); upd_which = 1; memset(cfg.warn_tone, '"', 23); memset(cfg.hostname, 'a', 32); memset(cfg.dev_name, 'b', 40); cfg.zb_dbm = -32; upd_pct = 55; c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && outb[out_len - 1] == '}' && strstr(outb, "\"upd\":[{\"new\":1,\"pct\":-1,\"ver\":\"9.9.9\",\"msg\":\"Version 9.9.9 gefunden\"},{\"new\":1,\"pct\":55,\"ver\":\"26.10.0.9\",\"msg\":\"Version 26.10.0.9 gefunden\"}],\"repo\":\"test/repo\",\"notes\":\"\"}") && strstr(outb, "\"rssi\":-61,\"losses\":2,\"dark\":1") && strstr(outb, "\"start\":\"Strom"), "Status mit laengsten Werten vollstaendig (%d Bytes)", out_len);
	c = req("GET /nichtda HTTP/1.1\r\n\r\n", 0);
	EXPECT(c == 404, "unbekannter Pfad -> 404");
	c = req("GARBAGE\r\n\r\n", 0);
	EXPECT(c == 400, "kaputte Anfrage -> 400");
	{ /* spare connections: 10 and 11 send nothing, 12 has a request */
	  const char *g = "GET /status HTTP/1.1\r\n\r\n"; int f;
	  closed = 0; sel_n = 1; for (f = 10; f <= 12; f++) { next_fd = f; FD_ZERO(&sel); FD_SET(3, &sel); serve(3); }
	  rq = g; rq_len = strlen(g); rq_pos = 0; out_len = 0; FD_ZERO(&sel); FD_SET(12, &sel); serve(3);
	  EXPECT(out_len > 100 && closed == 1 << 12, "stille Zusatzverbindungen blockieren die Anfrage nicht");
	  now += 21000; sel_n = 0; FD_ZERO(&sel); serve(3); EXPECT(closed == (7 << 10), "stille Verbindungen werden nach 20 s geschlossen");
	  closed = 0; sel_n = 1; FD_SET(3, &sel); for (f = 13; f <= 17; f++) { next_fd = f; now += 10; serve(3); }
	  EXPECT(closed == 1 << 13, "Liste voll: die aelteste stille Verbindung weicht"); }
	printf("%s\n", fails ? "FEHLER" : "ALLE WEB-TESTS OK");
	return fails != 0;
}
