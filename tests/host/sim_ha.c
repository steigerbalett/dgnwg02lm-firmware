/* Gateway-Simulator fuer Home Assistant: echte api.c, mdns.c, stream.c, audio.c, sounds.c und web.c mit echten Threads und Sockets.
 * Was der Lautsprecher bekaeme, landet in Echtzeit als 44100 Hz, 16 Bit, mono in <Datei>. Signal USR1 = Taster kurz gedrueckt.
 * Bauen: gcc -no-pie -DHOST_THREADS -DDGW_VERSION='"sim"' -Wno-pointer-to-int-cast -Iinc -I../../app/src ... (siehe run.sh)
 * Aufruf: dgw_sim_ha <eigene IP> <Datei> [mDNS 0/1], Umgebung DGW_PSM = Datei fuer die Einstellungen */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../../app/src/api.c"
#undef PORT
#define running mdns_running
#include "../../app/src/mdns.c"
#undef PORT
#undef running
#define body stream_body
#define fail stream_fail
#define left stream_left
#include "../../app/src/stream.c"
#undef body
#undef fail
#undef left
#undef RING
#define start audio_start
#define fill audio_fill
#include "../../app/src/audio.c"
#undef start
#undef fill
int luxtest_json(char *o, int n) { static int lx = 40; lx = lx * 5 / 2 % 30000; return snprintf(o, n, "{\"ok\":1,\"msg\":\"Gemessen\",\"gain\":[{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200},{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200},{\"avg10\":%d,\"min\":%d,\"max\":%d,\"n\":200}]}", lx * 5, lx / 2 - 3, lx / 2 + 3, lx * 10, lx - 5, lx + 5, lx * 20, lx * 2 - 9, lx * 2 + 9); }
#define lower web_lower
#define reason web_reason
#include "../../app/src/web.c"
int wlan_list_json(char *o, int n) { return 0; } int wlan_try(const char *s, const char *k, int t) { return 0; }	/* Einrichtungs-WLAN: mw320/tests */
#include "led_fx.h"
struct led_state led_state = { 0, 255, 255, 255, 255, 0, 0 };
char dev_id[8] = "a1b2c3", dev_ip[16]; volatile int lux_value = 214, rebooting, jn_busy; static FILE *spk; static char *spk_name;
int inet_aton(const char *s, struct in_addr *a) { unsigned b[4]; char x; if (sscanf(s, "%u.%u.%u.%u%c", b, b + 1, b + 2, b + 3, &x) != 4) return 0; a->s_addr = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24; return 1; }
unsigned long host_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000UL + t.tv_nsec / 1000000; } void os_thread_sleep(unsigned long t) { usleep(t >= 20000 ? 1000000 : t * 1000); /* die Pause vor einem neuen Versuch */ }
struct th { void (*f)(void *); void *a; }; static void *run_th(void *p) { struct th *t = p; t->f(t->a); return 0; }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { pthread_t x; struct th *h = malloc(sizeof *h); h->f = f; h->a = a; return pthread_create(&x, 0, run_th, h); }
int os_semaphore_create(os_semaphore_t *s, const char *n) { return sem_init(s, 0, 1); } int os_semaphore_get(os_semaphore_t *s, unsigned long w) { return w ? sem_wait(s) : sem_trywait(s); } int os_semaphore_put(os_semaphore_t *s) { return sem_post(s); }
int wlan_get_mac_address(uint8_t *m) { memcpy(m, "\x04\xcf\x8c\xa1\xb2\xc3", 6); return 0; } int wifi_set_mac_multicast_addr(const char *l, uint32_t n) { return 0; }
int led_signal(const char *c, const char *f, int s, int b) { printf("SIGNAL %s/%s/%d/%d\n", c, f, s, b); return !strcmp(c, "quark") ? -1 : 0; } void led_warn(int on) { printf("WARNUNG %d\n", on); } void led_pause(int on) {} int led_lit(void) { return 0; } int read_lux(void) { return 214; } int button_level(void) { return 1; } void GPIO_PinModeConfig(int p, int m) { printf("GPIO%d Modus %d\n", p, m); } void GPIO_SetPinDir(int p, int d) {}
void led_status(int m) {}
void led_wake(int l) { static int o; if (l != o) printf("SONNE %d\n", o = l); } void netz_time(const char *h) { printf("ZEITSERVER %s\n", h); }
void led_apply(void) { printf("LED an=%d bri=%d rgb=%d,%d,%d fx=%s regenbogen=%d\n", led_state.on, led_state.bri, led_state.r, led_state.g, led_state.b, led_effects[led_state.fx].key, led_state.rainbow); }
int mqtt_connected(void) { return 0; } void mqtt_publish_state(void) {} void mqtt_tones_changed(void) {} void mqtt_name_changed(void) {} void mqtt_button(const char *t) {} void mqtt_forget(void) { printf("mqtt_forget\n"); }
void reboot_later(int ms) { printf("Neustart\n"); rebooting = 1; os_thread_sleep(300); rebooting = 0; }
uint32_t crc32_mrvl(const void *d, uint32_t l, uint32_t c); int form_get(const char *b, const char *k, char *o, int l);
/* Audio-Register, Takt und DMA */
void GPIO_PinMuxFun(int p, int f) {} int GPIO_ReadPinLevel(int p) { return 0; } int CLK_GetClkStatus(int c) { return 1; } void CLK_RC32MEnable(void) {} void CLK_AupllDisable(void) {} void CLK_AupllEnable(CLK_AupllConfig_Type *c) {} void CLK_RefClkEnable(int s) {} void CLK_AupllRefClkSrc(int s) {} void CLK_ModuleClkEnable(int m) {} void CLK_SSPClkSrc(int i, int s) {}
static mdev_t ch; static const uint32_t *cur_b; static double due; int dma_drv_init(void) { return 0; } mdev_t *dma_drv_open(void) { return &ch; } int dma_drv_close(mdev_t *d) { return 0; }
static double nowf(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int dma_drv_transfer(mdev_t *d, dma_config_t *c) { cur_b = (const uint32_t *)(uintptr_t)c->dma_cfg.srcDmaAddr; if (nowf() > due + .02) due = nowf(); due += 512 / 44100.0; return 0; }
int dma_drv_wait_for_transfer_complete(mdev_t *d, uint32_t t) { double w = due - nowf(); if (w > 0) usleep(w * 1e6); if (source >= 0) for (int i = 0; i < 512; i++) { int16_t s = cur_b[2 * i] >> 16; fwrite(&s, 2, 1, spk); } fflush(spk); return 0; }
/* der Rest des Geraets */
static uint8_t FL[0x1000000]; static struct partition_entry PM = { 7, 0, "musicfw", 0x200000, 0xe00000, 1 }; struct partition_entry *part_get_layout_by_name(const char *n, short *i) { return &PM; }
void part_to_flash_desc(struct partition_entry *p, flash_desc_t *f) { f->fl_dev = 0; f->fl_start = p->start; f->fl_size = p->size; } mdev_t *flash_drv_open(int d) { return &ch; } int flash_drv_erase(mdev_t *d, unsigned long a, unsigned long n) { memset(FL + a, 0xff, n); return 0; }
int flash_drv_write(mdev_t *d, const uint8_t *b, uint32_t n, uint32_t a) { memcpy(FL + a, b, n); return 0; } int flash_drv_read(mdev_t *d, uint8_t *b, uint32_t n, uint32_t a) { memcpy(b, FL + a, n); return 0; }
/* der Zigbee-Chip: ein geloeschter meldet sich erst nach dem naechsten gelungenen Flashen wieder */
static char zb_v[16] = "26.10.0.1", zb_text[40]; static int zb_empty; static unsigned zb_n = 1, zb_left; static uint32_t zb_sum; static uint8_t zb_file[300000]; static char zb_new[16]; /* die Version aus der Datei */
const char *jn_version(void) { return zb_empty || !cfg.zb_on ? "" : zb_v; } const char *jn_version_text(void) { return !cfg.zb_on ? "ausgeschaltet" : zb_empty ? "nicht erkannt" : (sprintf(zb_text, "%s%s", zb_v, strcmp(zb_v, JN_NEWEST) ? ", neuer ist " JN_NEWEST : " (aktuell)"), zb_text); } int jn_empty(void) { return zb_empty; } int jn_joined(int *c) { *c = zb_empty || !cfg.zb_on ? 0 : 15; return cfg.zb_on ? !zb_empty : -1; } unsigned jn_changes(void) { return zb_n; } void jn_poll(void) {}
int jn_flash_begin(uint32_t t, int e, char *m, int l) { if (!cfg.zb_on) { snprintf(m, l, "Der Zigbee-Chip ist ausgeschaltet"); return -1; } if (t > sizeof zb_file) { snprintf(m, l, "zu gross"); return -1; } jn_busy = reboot_hold = 1; zb_left = t; zb_sum = 0; strcpy(zb_new, JN_NEWEST); printf("ZB Anfang %u%s\n", t, e ? ", Netz geloescht" : ""); return 0; } int jn_flash_data(const uint8_t *d, uint32_t n, char *m, int l) { if (!zb_empty) { zb_empty = 1; zb_n++; } static int broke; if (!broke && memmem(d, n, "erst kaputt", 11)) { broke = 1; snprintf(m, l, "Schreiben fehlgeschlagen"); return -1; } if (n > zb_left) return -1; const char *v = memmem(d, n, "Version: ", 9); if (v && memchr(v, 0, d + n - (const uint8_t *)v)) snprintf(zb_new, sizeof zb_new, "%s", v + 9); for (uint32_t i = 0; i < n; i++) zb_sum = zb_sum * 31 + d[i]; zb_left -= n; memcpy(zb_file, d, n); usleep(5000); return 0; }
void jn_flash_abort(void) { jn_busy = reboot_hold = 0; printf("ZB abgebrochen\n"); } int jn_flash_end(char *m, int l) { jn_busy = reboot_hold = 0; if (zb_left) return -1; strcpy(zb_v, zb_new); zb_empty = 0; zb_n++; printf("ZB fertig, Summe %u\n", zb_sum); snprintf(m, l, "JN5169 geschrieben und geprueft (155000 Bytes). Der Router laeuft"); return 0; }
int jn_info(char *o, int l) { return -1; } int jn_reviving(void) { return 0; } int jn_diag(char *o, int l) { return 0; } int jn_restart(char *m, int l) { return -1; } int jn_pair(char *m, int l) { return -1; } const char *jn_net(int *c) { *c = cfg.zb_on ? 15 : 0; return !cfg.zb_on ? "off" : zb_empty ? "none" : "joined"; } static int zb_dbm = 10; int jn_power(int *d) { *d = zb_dbm; return !zb_empty && cfg.zb_on; } int jn_quiet(void) { return zb_empty || !cfg.zb_on ? -1 : zb_dbm == JN_DBM_MIN ? 12 : 0; /* so leise hoert ihn niemand */ } int jn_power_can(void) { return !zb_empty && cfg.zb_on && !ver_newer("26.10.0.4", zb_v); } void jn_power_set(int d) { cfg_set_zb_dbm(d); zb_dbm = d; zb_n++; printf("ZB Leistung %d\n", d); } void jn_set_on(int v) { cfg_set_zb_on(v); zb_n++; printf("ZB %s\n", v ? "ein" : "aus"); }
volatile int lux_adc[2], lux_smooth = 214;
/* wie ota.c nur Groesse und Text pruefen, test_ota.c prueft das Original */
static const uint8_t *ota_key; void ota_need(const uint8_t *k) { ota_key = k; } static int ota_rd(uint8_t *b, uint32_t n, uint32_t at); static uint8_t ota_buf[700000]; static uint32_t ota_n, ota_tot; int ota_begin(uint32_t t, char *m, int l) { if (t > sizeof ota_buf) { snprintf(m, l, "zu gross"); return -1; } ota_tot = t; ota_n = 0; ota_key = NULL; return 0; } int ota_data(const uint8_t *d, uint32_t n, char *m, int l) { if (ota_n + n > ota_tot) return -1; memcpy(ota_buf + ota_n, d, n); ota_n += n; usleep(2000); return 0; }
static int ota_rd(uint8_t *b, uint32_t n, uint32_t at) { memcpy(b, ota_buf + at, n); return 0; }
int ota_end(char *m, int l) { if (ota_key && sign_check(ota_n, ota_rd, ota_key) != SIGN_OK) { printf("OTA ohne gueltige Unterschrift\n"); snprintf(m, l, "Unterschrift falsch"); return -1; } int ok = ota_n == ota_tot && memmem(ota_buf, ota_n, "DGNWG02LM Firmware", 18); uint32_t s = 0; for (uint32_t i = 0; i < ota_n; i++) s = s * 31 + ota_buf[i]; printf("OTA %u Bytes, Summe %u, %s\n", ota_n, s, ok ? "ok" : "fremd"); snprintf(m, l, ok ? "geschrieben" : "Datei ist fuer ein anderes Geraet"); return ok ? 0 : -1; } void ota_abort(void) { printf("OTA abgebrochen\n"); } void fw_bank_info(char *o, int l) { snprintf(o, l, "aktiv 0x16a000 (Gen 14), Reserve 0xa000 (Gen 13), je 600 KB"); } int fw_switch_to_other(char *m, int l) { return -1; }
int httpd_send_response(void *r, const char *a, const char *b, int c, const char *d) { return 0; } void wm_wlan_set_httpd_handlers(void *h, int n) {}
static void press(int s) { if (!button_ends()) button_press(1); }
static void guard_main(void *a) { for (;;) { usleep(1000000); guard_step(host_ms()); } }
int main(int argc, char **argv) {
	uint32_t base[3] = { 0x460D0000, 0x480A0000, 0x48010000 }; setvbuf(stdout, 0, _IOLBF, 0); signal(SIGUSR1, press); signal(SIGPIPE, SIG_IGN);
	for (int i = 0; i < 3; i++) if (mmap((void *)(uintptr_t)base[i], 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return perror("mmap"), 1;
	strcpy(dev_ip, argv[1]); cfg_load(); spk = fopen(argv[2], "wb"); memset(FL, 0xff, sizeof FL); snd_init(); audio_init(); web_start(); stream_init(); guard_link(1); alive_wlan(1); { os_thread_t t; os_thread_create(&t, "sensor", guard_main, 0, 0, 0); } api_start(); if (argc < 4 || atoi(argv[3])) mdns_start(); for (;;) sleep(1000); }
