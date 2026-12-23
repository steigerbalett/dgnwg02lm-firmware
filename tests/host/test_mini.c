/* Weboberflaeche der Initial-Version: echte web.c mit DGW_MINI. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define DGW_MINI
#define DGW_VERSION "0.7.0"
#define reboot_later test_reboot_later
#include "../../app/src/web.c"
int wlan_list_json(char *o, int n) { return 0; } static char tried[2][65]; int wlan_try(const char *s, const char *k, int t) { strcpy(tried[0], s); strcpy(tried[1], k); return 0; }
static const char *rq; static int rq_len, rq_pos; static char outb[90000]; static int out_len;
int lwip_recv(int fd, void *b, int n, int f) { if (rq_pos >= rq_len) return 0; int c = 1 + rand() % 700; if (c > n) c = n; if (c > rq_len - rq_pos) c = rq_len - rq_pos; memcpy(b, rq + rq_pos, c); rq_pos += c; return c; }
int lwip_send(int fd, const void *b, int n, int f) { memcpy(outb + out_len, b, n); out_len += n; return n; }
int lwip_socket(int a, int b, int c) { return 3; } int lwip_setsockopt(int fd, int l, int o, const void *v, int n) { return 0; } int lwip_bind(int fd, struct sockaddr *a, int n) { return 0; } int lwip_listen(int fd, int n) { return 0; } int lwip_accept(int fd, struct sockaddr *a, socklen_t *l) { return -1; } int lwip_close(int fd) { return 0; } int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t) { return 0; }
unsigned long host_ms(void) { return 5000; } void os_thread_sleep(unsigned long t) {} int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
#include "stubs_alive.h"
struct dgw_cfg cfg; volatile int lux_value; static int rebooted, note, bank, conf = 1, used; static char P[4][8]; void pm_reboot_soc(void) {}
void led_status(int m) {} void test_reboot_later(int ms) { rebooted = ms; } void restart_note(int w) { note = w; } const char *start_reason(void) { return "Strom eingeschaltet"; } void setup_used(void) { used++; } void cfg_set_confirmed(int v) { conf = v; }
int psm_get_single(const char *m, const char *k, char *o, unsigned l) { return -1; } int psm_set_single(const char *m, const char *k, const char *v) { strcpy(P[!strcmp(k, "configured") ? 0 : !strcmp(k, "setup_tmp") ? 1 : !strcmp(k, "bootcnt") ? 2 : 3], v); return 0; }
void fw_bank_info(char *o, int l) { snprintf(o, l, "aktiv 0x16a000 (Gen 14), Reserve 0xa000 (Gen 13)"); } int fw_switch_to_other(char *m, int l) { bank++; snprintf(m, l, "umgeschaltet"); return 0; }
static long got; static uint32_t sum; int ota_begin(uint32_t t, char *m, int l) { got = sum = 0; return 0; } int ota_data(const uint8_t *d, uint32_t n, char *m, int l) { for (uint32_t i = 0; i < n; i++) sum = sum * 31 + d[i]; got += n; return 0; } int ota_end(char *m, int l) { snprintf(m, l, "geschrieben"); return 0; } static int aborts; void ota_abort(void) { aborts++; }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int req(const char *r, int len) { struct req q; memset(&q, 0, sizeof(q)); rq = r; rq_len = len ? len : strlen(r); rq_pos = 0; out_len = 0; q.fd = 3; int rc = read_request(&q); if (rc > 0) send_msg(3, rc, 0, "Fehler"); else if (rc == 0) handle(&q); outb[out_len] = 0; return atoi(outb + 9); }
#define X " HTTP/1.1\r\nX-DGW: 1\r\n\r\n"
int wlan_get_mac_address(uint8_t *m) { memcpy(m, "\x04\xcf\x8c\xa1\xb2\xc3", 6); return 0; }
int main(void) {
	static char big[80000]; int c, hl; uint32_t s = 0; strcpy(dev_ip, "192.168.1.50");
	c = req("GET / HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "Initial-Version") && strstr(outb, "</html>") && out_len < 12000, "Seite (%d Bytes)", out_len);
	c = req("GET /status HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "{\"version\":\"0.7.0 initial\",\"ip\":\"192.168.1.50\"") && outb[out_len - 1] == '}' && out_len < 500, "Status: %s", strstr(outb, "{"));
	hl = sprintf(big, "POST /ota HTTP/1.1\r\nX-DGW: 1\r\nContent-Length: 70000\r\n\r\n"); for (int i = 0; i < 70000; i++) { big[hl + i] = (char)(i * 7 + (i >> 8)); s = s * 31 + (uint8_t)big[hl + i]; }
	c = req(big, hl + 70000); EXPECT(c == 200 && got == 70000 && sum == s && rebooted && note == WHY_UPDATE, "Update: 70000 Bytes, Neustart"); rebooted = 0; c = req(big, hl + 3000); EXPECT(c == 400 && aborts == 1 && !rebooted, "abgebrochen -> 400");
	c = req("POST /ota HTTP/1.1\r\nContent-Length: 5\r\n\r\nabcde", 0); EXPECT(c == 403, "ohne X-DGW -> 403"); strcpy(cfg.web_pass, "geheim"); c = req("GET / HTTP/1.1\r\n\r\n", 0); EXPECT(c == 401, "Web-Passwort gilt auch hier"); cfg.web_pass[0] = 0;
	c = req("POST /rollback" X, 0); EXPECT(c == 200 && bank == 1 && !conf && !strcmp(P[2], "0") && !strcmp(P[3], "0"), "andere Bank: laeuft die nicht, kommt die Initial-Version zurueck"); c = req("POST /wlan" X, 0); EXPECT(c == 200 && !strcmp(P[0], "0") && !strcmp(P[1], "0") && note == WHY_SETUP, "WLAN neu einrichten");
	EXPECT(req("GET /diag HTTP/1.1\r\n\r\n", 0) == 404 && req("POST /jn5169" X, 0) == 404 && req("POST /config" X, 0) == 404 && req("POST /test/led" X, 0) == 404, "alles andere gibt es nicht");
	in_setup = 1; c = req("GET /generate_204 HTTP/1.1\r\n\r\n", 0); EXPECT(c == 200 && strstr(outb, "/sys/network") && used == 1, "Einrichtungsseite fuer jede Adresse");
	c = req("POST /sys/network HTTP/1.1\r\nContent-Length: 57\r\n\r\n{\"ssid\":\"gr\303\274n \\\"5\\\"\",\"security\":4,\"key\":\"a\\\"b\\\\c d1234\"}", 0); EXPECT(c == 200 && !strcmp(tried[0], "gr\303\274n \"5\"") && !strcmp(tried[1], "a\"b\\c d1234"), "WLAN-Name und Passwort mit Anfuehrungszeichen und Backslash: %s, %s", tried[0], tried[1]);
	c = req("POST /sys/network HTTP/1.1\r\nContent-Length: 14\r\n\r\n{\"key\":\"1234\"}", 0); EXPECT(c == 400, "  ohne Namen -> 400");
	printf(fails ? "%d FEHLER\n" : "ALLE TESTS OK\n", fails); return fails != 0;
}
