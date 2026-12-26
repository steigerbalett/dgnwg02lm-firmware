/* Anmeldung der Entitaeten ueber MQTT. Gibt jede Nachricht als Zeile "Thema<TAB>Inhalt" aus, test_mqtt.py prueft sie. */
#include "../../app/src/mqtt.c"
#include "led_fx.h"
#include "tones_list.h"
struct dgw_cfg cfg = { .mqtt_host = "192.168.1.10", .mqtt_port = 1883, .mqtt_user = "gateway", .volume = 60 };
struct led_state led_state = { 1, 200, 255, 122, 0, 1 }; volatile int lux_value = 214;
unsigned long host_ms(void) { return 0; } void os_thread_sleep(unsigned long t) {} int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
int net_send(int fd, const void *b, int n, int ms) { return n; }
const char *jn_version_text(void) { return "26.10.0.1, neuer ist 26.10.0.2"; } static int net = 1, quiet; int jn_quiet(void) { return quiet; } int jn_power(int *d) { *d = -9; return 1; } int jn_power_can(void) { return net > 0; } static int power_set = 99; void jn_power_set(int d) { power_set = d; } const char *dev_name(void) { return cfg.dev_name[0] ? cfg.dev_name : DGW_PRODUCT; } int jn_joined(int *c) { *c = net > 0 ? 15 : 0; return net; } unsigned jn_changes(void) { return 7; }
struct own_tone own_tones[SND_SLOTS] = { { .samples = 1000, .name = "T\303\274rgong" } }; int snd_find(const char *n) { return -1; } void pm_reboot_soc(void) {}
int siren_active(void) { return 0; } const char *start_reason(void) { return "Strom eingeschaltet"; } static const char *zb = "26.10.0.1"; const char *update_url(int w) { return cfg.upd_git ? "git" : ""; } const char *update_notes(int w) { return w ? "" : "https://github.com/x/y/releases/tag/v0.9.9"; } const char *update_installed(int w) { return w ? zb : DGW_VERSION; } const char *update_latest(int w) { return w ? "26.10.0.2" : "0.9.9"; } int update_percent(int w) { return w ? 40 : -1; }
uint32_t uptime_s(void) { return 4000000000u; } unsigned wlan_losses(void) { return 2; } int wlan_rssi(void) { return -61; }
int MQTTSerialize_publish(unsigned char *b, int size, int dup, int qos, int retain, unsigned short id, MQTTString t, unsigned char *p, int len) {
	printf("%s\t%.*s\n", t.cstring, len, p); return (int)strlen(t.cstring) + len + 8 > size ? 0 : len; }
void led_apply(void) {} static char sig[60]; int led_signal(const char *c, const char *f, int n, int b) { snprintf(sig, 60, "%s/%s/%d/%d", c, f, n, b); return 0; } void siren_start(const char *t, int n, int v) {} void siren_stop(void) {} void cfg_set_volume(int v) {} void restart_note(int w) {} void update_install(int w, int e) {} int jn_restart(char *m, int l) { return 0; }
static char wake_got[60]; const char *wake_set_name(int i) { static const char *const n[] = { "Einmal", "T\303\244glich", "Montag bis Freitag", "Samstag und Sonntag", "Eigene Tage", 0 }; return n[i]; } const char *wake_days(void) { return "Montag bis Freitag"; } int wake_tone(void) { return 6; } int wake_state(void) { return WAKE_RING; } int wake_set(const char *k, const char *v) { snprintf(wake_got, 60, "%s=%s", k, v); return 0; }
int main(void) {
	cfg.wk_on = 1; cfg.wk_time = 6 * 60 + 5; cfg.wk_vol = 60; cfg.wk_light = 15; strcpy(dev_id, "a1b2c3"); strcpy(dev_ip, "192.168.1.50"); connected = 1; sock = 3;
	publish_discovery(); publish_diag(); mqtt_publish_state();
	cfg.upd_git = 1; mqtt_tones_changed(); mqtt_publish_state();
	zb = ""; strcpy(dev_id, "leer"); mqtt_publish_state(); net = 0; publish_diag(); strcpy(dev_id, "still"); net = -1; publish_diag(); net = 1; strcpy(dev_id, "stumm"); quiet = 8; publish_diag(); strcpy(dev_id, "alt"); quiet = -1; publish_diag(); quiet = 0; net = -1; strcpy(dev_id, "a1b2c3");
	{ char t[] = "dgw/a1b2c3/wake/time", m[] = "07:30:00"; connected = 0; on_message(t, m); printf("befehl\t%s\n", wake_got); char t2[] = "dgw/a1b2c3/wake/stop", m2[] = "PRESS"; on_message(t2, m2); printf("knopf\t%s\n", wake_got); connected = 1; }
	{ char t[] = "dgw/a1b2c3/signal", m[] = "{\"color\":\"red\",\"effect\":\"Blink\",\"duration\":7,\"brightness\":50}", o[] = "{\"farbe\":\"rot\",\"effekt\":\"Blinken\",\"dauer\":8,\"helligkeit\":40}"; on_message(t, m); printf("signal\t%s\n", sig); on_message(t, o); printf("signal-alt\t%s\n", sig); }
	{ static const char *const e[] = { "Rainbow", "Fast blink", "Regenbogen", "Blinken", "quark" }; char t[] = "dgw/a1b2c3/light/set", m[60], r[60] = ""; for (int i = 0; i < 5; i++) { snprintf(m, 60, "{\"state\":\"ON\",\"effect\":\"%s\"}", e[i]); connected = 0; on_message(t, m); connected = 1; snprintf(r + strlen(r), 60 - strlen(r), "%s%d%d", i ? " " : "", led_state.rainbow, led_state.fx); } printf("effekte\t%s\n", r); }
	{ static const char *const v[] = { "-12", "10", "-32", "11", "-33", "", "quark" }; char t[] = "dgw/a1b2c3/zigbee/power", m[12], r[60] = ""; for (int i = 0; i < 7; i++) { power_set = 99; strcpy(m, v[i]); on_message(t, m); snprintf(r + strlen(r), 60 - strlen(r), "%s%d", i ? " " : "", power_set); } printf("leistung\t%s\n", r); }
	{ static char b[330]; memset(cfg.dev_name, 'x', 40); strcpy(dev_ip, "192.168.100.100"); dev_block(b, sizeof b); printf("block\t%d\n", (int)strlen(b)); strcpy(cfg.dev_name, "Gateway K\303\274che"); strcpy(dev_id, "neu"); cfg.upd_git = 0; mqtt_name_changed(); strcpy(dev_id, "a1b2c3"); }
	printf("---\t\n"); mqtt_forget(); return 0; }
