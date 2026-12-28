/* Gateway-Simulator: echte web.c und jn5169.c hinter echten Sockets, fuer Tests der Oberflaeche.
 * Bauen: gcc -Iinc -I../../app/src -o /tmp/dgw_sim sim.c sim_net.c ../../app/src/jn5169.c ../../app/src/sounds.c ../../app/src/util.c ../../app/src/name.c ../../app/src/clock.c ../../app/src/english.c
 * Aufruf: dgw_sim <Port> [Antwortcode des Chips beim Lesen, 247 = gesperrt, -1 = stumm]
 * Neustarts (Update, Knopf) dauern 5 s, in denen der Simulator nicht erreichbar ist. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#define reboot_later sim_reboot_later
#include "../../app/src/web.c"
#undef reboot_later
#define clock_zone stub_zone	/* the real ones are in clock.c */
#define clock_server stub_server
int wlan_list_json(char *o, int n) { return 0; } int wlan_try(const char *s, const char *k, int t) { return 0; }	/* Einrichtungs-WLAN: mw320/tests */
int luxtest_json(char *o, int n) { static int lx = 40; lx = lx * 5 / 2 % 30000; return snprintf(o, n, "{\"ok\":1,\"msg\":\"Gemessen\",\"gain\":[{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200},{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200},{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200}]}", lx * 5, lx / 2 - 3, lx / 2 + 3, lx * 10, lx - 5, lx + 5, lx * 20, lx * 2 - 9, lx * 2 + 9); }
#include "mdev_uart.h"
#include "mock_jn.h"
#include <signal.h>
int real_server(int port); int real_accept(int s); int real_select(int n, void *r, void *tv);
int lwip_recv(int fd, void *b, int n, int f) { return read(fd, b, n); }
int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv) { return real_select(n, r, tv); }
int lwip_send(int fd, const void *b, int n, int f) { return write(fd, b, n); }
int lwip_socket(int a, int b, int c) { return -1; } int lwip_setsockopt(int fd, int l, int o, const void *v, int n) { return 0; }
int lwip_bind(int fd, struct sockaddr *a, int n) { return 0; } int lwip_listen(int fd, int n) { return 0; }
int lwip_accept(int fd, struct sockaddr *a, socklen_t *l) { return real_accept(fd); } int lwip_close(int fd) { return close(fd); }
#include "stubs_alive.h"
struct dgw_cfg cfg = { .setup_auto = 1, .night_lx = 10, .night_led = 20, .night_vol = 40, .warn_wlan = 60, .warn_ha = 600, .warn_sec = 10, .warn_tone = "alarm", .mqtt_host = "192.168.1.10", .mqtt_port = 1883, .mqtt_user = "gateway", .led_order = 1, .volume = 60, .api_key_set = 1, .confirmed = 1, .btn_stop = 1, .zb_on = 1 };
volatile int lux_value = 214; static unsigned long boot; static int reboot_ms;
unsigned long host_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000UL + t.tv_nsec / 1000000 - boot; }
void os_thread_sleep(unsigned long t) {} void pm_reboot_soc(void) {}
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
#include "led_fx.h"
#include "stubs_guard.h"
struct led_state led_state = { 1, 200, 255, 122, 0, 1 }; void led_apply(void) {} void led_status(int m) {} void cfg_save(void) {}
int mqtt_connected(void) { return !cfg.ha_direct; } void ha_state_changed(void) {} int api_clients(void) { return cfg.ha_direct; } int api_encrypted(void) { return cfg.api_key_set; } void api_forget_key(void) { cfg.api_key_set = 0; printf("forget_key\n"); fflush(stdout); } int stream_state(void) { return 0; } const char *stream_last(void) { return "ok"; } int stream_diag(char *o, int l) { return 0; } void mqtt_forget(void) { printf("mqtt_forget\n"); } int siren_active(void) { return 0; } void siren_start(const char *t, int s, int v) { printf("ton %s %d\n", t, s); fflush(stdout); } void siren_stop(void) {} void ha_tones_changed(void) {}
#include "tones_list.h"
static uint8_t FL[0x1000000]; static mdev_t fdev; static struct partition_entry PM = { 7, 0, "musicfw", 0x200000, 0xe00000, 1 }; struct partition_entry *part_get_layout_by_name(const char *n, short *i) { return &PM; }
void part_to_flash_desc(struct partition_entry *p, flash_desc_t *f) { f->fl_dev = 0; f->fl_start = p->start; f->fl_size = p->size; } mdev_t *flash_drv_open(int d) { return &fdev; } int flash_drv_erase(mdev_t *d, unsigned long a, unsigned long n) { memset(FL + a, 0xff, n); return 0; }
int flash_drv_write(mdev_t *d, const uint8_t *b, uint32_t n, uint32_t a) { memcpy(FL + a, b, n); return 0; } int flash_drv_read(mdev_t *d, uint8_t *b, uint32_t n, uint32_t a) { memcpy(b, FL + a, n); return 0; }
void sim_reboot_later(int ms) { reboot_ms = ms; } int psm_set_single(const char *m, const char *k, const char *v) { printf("psm %s.%s=%s\n", m, k, v); return 0; }
int audio_result(void) { return 1; } int audio_rate(void) { return 44092; } int crash_diag(char *o, int l) { return 0; } int log_text(char *o, int l) { return snprintf(o, l, "Keine Ausgaben gespeichert.\n"); } int audio_diag(char *o, int l) { return snprintf(o, l, "[Ton]\nSimulator\n"); }
void fw_bank_info(char *o, int l) { snprintf(o, l, "aktiv 0x16a000 (Gen 14), Reserve 0xa000 (Gen 13)"); } int fw_switch_to_other(char *m, int l) { snprintf(m, l, "umgeschaltet"); return 0; }
int ota_begin(uint32_t t, char *m, int l) { return 0; } int ota_data(const uint8_t *d, uint32_t n, char *m, int l) { return 0; } int ota_end(char *m, int l) { snprintf(m, l, "geschrieben"); return 0; } void ota_abort(void) {}
int httpd_send_response(void *r, const char *a, const char *b, int c, const char *d) { return 0; } void wm_wlan_set_httpd_handlers(void *h, int n) {}
int wlan_get_mac_address(uint8_t *m) { memcpy(m, "\x04\xcf\x8c\xa1\xb2\xc3", 6); return 0; }
void netz_time(const char *s) {}
int main(int argc, char **argv) { struct dgw_cfg new = cfg; host_step();
	signal(SIGPIPE, SIG_IGN); int port = atoi(argv[1]), ls = real_server(port); read_status = argc > 2 ? atoi(argv[2]) : 0;
	if (read_status == 1) { locked = 1; read_status = 0; }	/* wie das echte Geraet */
	if (read_status < 0) lost_id = 1 << 30;
	strcpy(dev_id, "a1b2c3"); strcpy(dev_ip, "192.168.1.50"); for (unsigned i = 0; i < sizeof jf; i++) jf[i] = i * 7 + (i >> 9); jn_init(); snd_init();
	boot = host_ms() - 7200000;
	net_state = argc > 3 ? atoi(argv[3]) : 1; ver_text = argc > 4 ? argv[4] : NULL;
	for (unsigned long join = 0;;) { serve(ls);
		if (net_state) join = 0; else if (!join) join = host_ms() + 8000; else if (host_ms() > join) net_state = 1;	/* nach 8 s ist ein Netz da */
		if (reboot_ms) { usleep(reboot_ms * 1000); reboot_ms = 0; if (factory) cfg = new; factory = 0; close(ls); for (int i = 0; i < WAITING; i++) if (wait_c[i].since) { close(wait_c[i].fd); wait_c[i].since = 0; } usleep(5000000); boot += host_ms(); ls = real_server(port); } } }
