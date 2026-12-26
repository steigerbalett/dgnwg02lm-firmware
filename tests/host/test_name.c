/* Hostname: Pruefung, Vorgabe aus der MAC-Adresse und die Antworten im Netz (echte name.c und mdns.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/name.c"
#include "../../app/src/mdns.c"
struct dgw_cfg cfg;
static uint8_t MAC[6]; static int rc; int wlan_get_mac_address(uint8_t *m) { memcpy(m, MAC, 6); return rc; }
int wifi_set_mac_multicast_addr(const char *l, uint32_t k) { return 0; } void os_thread_sleep(unsigned long t) { } unsigned long host_ms(void) { return 1; }
int os_thread_create(os_thread_t *t, const char *nm, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
int lwip_socket(int a, int b, int c) { return -1; } int lwip_bind(int f, struct sockaddr *a, int l) { return 0; } int lwip_close(int f) { return 0; } int lwip_setsockopt(int f, int l, int o, const void *v, int k) { return 0; }
int lwip_select(int k, fd_set *r, fd_set *w, fd_set *e, struct timeval *t) { return 0; } int lwip_sendto(int f, const void *b, int k, int fl, const struct sockaddr *a, int l) { return k; } int lwip_recvfrom(int f, void *b, int k, int fl, struct sockaddr *a, socklen_t *l) { return 0; }
static int fails; void pm_reboot_soc(void) { }
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int ask(const char *who, int type) { static uint8_t q[300]; int l, ql = 0; n = 0; u16(0); u16(0); u16(1); u16(0); u16(0); u16(0); name(who); u16(type); u16(1); l = n; memcpy(q, out, l); return asked(q, l, &ql); }
static void names(void) { int i; snprintf(host, sizeof(host), "%s.local", host_name()); for (i = 0; host[i]; i++) if (host[i] >= 'A' && host[i] <= 'Z') host[i] += 32; snprintf(old, sizeof(old), "dgw-%s.local", dev_id); snprintf(inst, sizeof(inst), "dgw-%s." SERVICE, dev_id); }
int main(void)
{
	const char *good[] = { "a", "Flur", "gateway-2", "4711", "12345678901234567890123456789012" }, *bad[] = { "", "-a", "a-", "-", "a b", "a_b", "a.b", "K\303\274che", "a\"b", "<b>", "123456789012345678901234567890123" };
	unsigned i; int m = 0; static uint8_t q[99]; strcpy(dev_id, "a1b2c3"); strcpy(dev_ip, "192.168.1.50");
	for (i = 0; i < sizeof(good) / sizeof(*good); i++) EXPECT(host_ok(good[i]), "erlaubt: %s", good[i]);
	for (i = 0; i < sizeof(bad) / sizeof(*bad); i++) EXPECT(!host_ok(bad[i]), "abgelehnt: '%s'", bad[i]);
	host_step(); EXPECT(!strcmp(host_name(), "DGNWG02LM"), "ohne MAC-Adresse: %s", host_name());
	memcpy(MAC, "\x04\xcf\x8c\xa1\x0b\xc3", 6); rc = -1; host_step(); EXPECT(!strcmp(host_name(), "DGNWG02LM"), "WLAN-Chip noch nicht bereit");
	rc = 0; host_step(); EXPECT(!strcmp(host_name(), "DGNWG02LM-0BC3"), "Vorgabe mit den letzten vier Zeichen: %s", host_name());
	names(); EXPECT(ask("DGNWG02LM-0BC3.local", T_A) && ask("dgnwg02lm-0bc3.LOCAL", T_A) && ask("dgw-a1b2c3.local", T_A) && !ask("dgnwg02lm.local", T_A) && ask("_esphomelib._tcp.local", T_PTR), "Namen .local: neuer und bisheriger");
	strcpy(cfg.hostname, "12345678901234567890123456789012"); names(); EXPECT(!strcmp(host_name(), cfg.hostname) && ask("12345678901234567890123456789012.local", T_A), "eigener Name mit 32 Zeichen");
	for (cfg.api_key_set = 0; cfg.api_key_set < 2; cfg.api_key_set++) { build(1, q, sizeof(q), 0x3201a8c0); if (n > m) m = n; }
	EXPECT(m < (int)sizeof(out) - 50, "groesste Antwort: %d von %d Bytes", m, (int)sizeof(out));
	EXPECT(!strcmp(dev_name(), "Xiaomi Gateway 2") && memmem(out, n, "\x1e" "friendly_name=Xiaomi Gateway 2", 31), "Name fuer Home Assistant: Vorgabe"); memset(cfg.dev_name, 'x', 40); cfg.api_key_set = 0; build(1, q, sizeof(q), 0x3201a8c0); EXPECT(n > m && n < (int)sizeof(out) - 50 && memmem(out, n, "\x36" "friendly_name=xxxxxxxx", 23), "  eigener mit 40 Zeichen: %d Bytes", n); strcpy(cfg.dev_name, "K\303"); EXPECT(!strcmp(dev_name(), "Xiaomi Gateway 2"), "  unbrauchbar im Flash: Vorgabe");
	strcpy(cfg.hostname, "kaputt.\""); EXPECT(!strcmp(host_name(), "DGNWG02LM-0BC3"), "unbrauchbarer Name im Flash: Vorgabe");
	printf(fails ? "FEHLER\n" : "ALLE TESTS OK\n");
	return !!fails;
}
