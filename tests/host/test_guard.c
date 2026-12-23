/* Nachtmodus, Warnung bei Ausfall: echte guard.c auf einer nachgebauten Uhr, ein Schritt je Sekunde. */
#include <stdio.h>
#include <string.h>
#include "../../app/src/guard.c"
struct dgw_cfg cfg; struct led_state led_state; static int applied, changed_; static char event[16]; void led_apply(void) { applied++; } void ha_state_changed(void) { changed_++; } void button_event(const char *t) { strcpy(event, t); }
/* Abgleich wie in sensor.c, dort mit der Hardware */
int lux_cal(int raw) { return raw < 0 || !cfg.lux_raw || !cfg.lux_ref ? raw : raw * cfg.lux_ref / cfg.lux_raw; }
 volatile int rebooting; static uint32_t now; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t; }
static int ha, room, ring, pause_on, pauses, warn_led, tone_until, tones; static char tone[24];
int api_clients(void) { return ha; } int mqtt_connected(void) { return 0; } int stream_state(void) { return 0; } void update_step(uint32_t t) {}
int read_lux(void) { return room < 0 ? -1 : room + (ring && !pause_on ? 300 : 0); } int led_lit(void) { return ring; } void led_pause(int on) { pause_on = on; pauses += on; } void led_warn(int on) { warn_led = on; }
static uint32_t tone_at; int siren_active(void) { return tone_until && now - tone_at < (uint32_t)tone_until; } void siren_start(const char *t, int s, int v) { snprintf(tone, 24, "%s", t); tone_at = now; tone_until = s * 1000; tones++; } void siren_stop(void) { tone_until = 0; }
static int wake_st, wake_press, wake_steps; int wake_button(void) { return wake_press; } int wake_state(void) { return wake_st; } void wake_step(uint32_t t) { wake_steps++; } void clock_step(void) {}
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static int first; /* Sekunden bis zur ersten Warnung */
static void sec(int n) { first = -1; for (int i = 0; i < n; i++) { now += 1000; guard_step(now); if (warn_state() && first < 0) first = i + 1; } }
static void link(int up) { guard_link(up); if (!up) ha = 0; }
static void fresh(void) { link(1); ha = 1; tone_until = 0; tones = 0; sec(400); }
int main(void) {
	cfg = (struct dgw_cfg){ .ha_direct = 1, .volume = 60, .night_lx = 10, .night_led = 20, .night_vol = 40, .warn_wlan = 60, .warn_ha = 600, .warn_sec = 10, .warn_tone = "alarm" };
	uint32_t start[2] = { 1000, 4294967295u - 700000 };
	room = 0; now = 1000; sec(100); EXPECT(!night_active() && night_percent(20) == 100, "Nachtmodus aus: nie Nacht");
	for (int k = 0; k < 2; k++) { printf("--- Uhr beginnt bei %u\n", start[k]); now = start[k]; cfg.night = 1; room = 200; sec(60);
		EXPECT(!night_active(), "Tag"); room = 3; sec(20); EXPECT(!night_active(), "kurz dunkel: noch nicht"); room = 200; sec(3); room = 3; sec(28); EXPECT(!night_active(), "Zaehlung beginnt von vorn"); sec(5); EXPECT(night_active() && night_percent(20) == 20, "30 s dunkel: Nacht");
		room = 14; sec(100); EXPECT(night_active(), "knapp ueber der Grenze: bleibt Nacht"); room = 40; sec(35); EXPECT(!night_active(), "hell: Tag"); room = 12; sec(100); EXPECT(!night_active(), "knapp ueber der Grenze: bleibt Tag");
		room = 3; sec(40); ring = 1; pauses = 0; sec(60); EXPECT(night_active() && pauses == 1, "Ring an: bleibt Nacht, obwohl der Sensor den Ring sieht"); sec(1200); EXPECT(pauses == 3 && night_active() && !pause_on, "  alle 10 min ein kurzer Blick (%d)", pauses); room = 300; sec(610); EXPECT(!night_active(), "  wird es draussen hell, wird es auch mit Ring Tag");
		ring = 0; room = -1; sec(100); EXPECT(!night_active(), "ohne Sensor aendert sich nichts"); cfg.night = 0; }
	/* Warnung */
	fresh(); link(0); sec(3600); EXPECT(!warn_state() && !warn_led && !tones, "Warnung ist aus: nichts passiert"); link(1);
	for (int k = 0; k < 2; k++) { printf("--- Uhr beginnt bei %u\n", start[k]); cfg.warn = 0; sec(1); now = start[k]; cfg.warn = 1; cfg.warn_sec = 10; fresh(); EXPECT(!warn_state(), "alles da: Ruhe");
		link(0); sec(300); EXPECT(warn_state() == WARN_WLAN && first >= 60 && first <= 62 && warn_led && tones == 1 && !strcmp(tone, "alarm") && !siren_active(), "WLAN weg: Warnung nach %d s, Ton 10 s, Licht bleibt", first);
		link(1); sec(20); EXPECT(warn_state(), "WLAN wieder da: noch 30 s abwarten"); ha = 1; sec(15); EXPECT(!warn_state() && !warn_led, "  dann ist sie vorbei");
		fresh(); for (int i = 0; i < 3; i++) { link(0); sec(5); if (i < 2) EXPECT(!warn_state(), "Abbruch %d", i + 1); link(1); sec(i < 2 ? 15 : 0); }
		EXPECT(warn_state() == WARN_JAM && tones == 1, "drei Abbrueche in zwei Minuten: Stoerung gemeldet"); ha = 1; sec(60); EXPECT(warn_state() == WARN_JAM, "  bleibt, solange die Abbrueche frisch sind"); sec(120); EXPECT(!warn_state() && !warn_led, "  danach von selbst vorbei");
		fresh(); for (int i = 0; i < 6; i++) { link(0); sec(8); link(1); ha = 1; sec(100); } EXPECT(!warn_state() && !tones, "einzelne Abbrueche mit Abstand: keine Warnung");
		fresh(); link(0); sec(100); EXPECT(warn_state() == WARN_WLAN && button_ends() && !button_ends(), "Tastendruck beendet die Anzeige, der naechste ist wieder ein normaler"); sec(5); EXPECT(!warn_led && !siren_active() && warn_state() == WARN_WLAN, "  Licht und Ton aus"); sec(600); EXPECT(tones == 1 && !warn_led, "  und bleiben aus, bis das WLAN wieder da war"); link(1); ha = 1; sec(40); EXPECT(!warn_state(), "  danach scharf fuer das naechste Mal"); sec(100); link(0); sec(70); EXPECT(warn_led && warn_state(), "  naechster Ausfall warnt wieder"); link(1); ha = 1;
		sec(400); EXPECT(!warn_state(), "Ruhe"); tones = 0; ha = 0; sec(590); EXPECT(!warn_state(), "Home Assistant startet neu (unter 10 min): keine Warnung"); sec(20); EXPECT(warn_state() == WARN_HA && tones == 1, "Home Assistant 10 min weg: Warnung"); ha = 1; sec(3); EXPECT(!warn_state() && !siren_active(), "  sofort vorbei, wenn es wieder da ist");
		cfg.warn_sec = 0; fresh(); link(0); sec(70); EXPECT(warn_led && !tones, "nur Licht, wenn die Tondauer 0 ist"); link(1); ha = 1; sec(60); cfg.warn_sec = 10;
		fresh(); siren_start("gong", 600, 60); tones = 0; link(0); sec(70); EXPECT(warn_led && !tones && siren_active(), "laeuft schon ein Alarm, bleibt er"); button_ends(); sec(2); EXPECT(siren_active(), "  Tastendruck nimmt nur die Warnung weg"); siren_stop(); link(1); ha = 1; sec(200);
		fresh(); link(0); sec(70); cfg.warn = 0; sec(1); EXPECT(!warn_led && !siren_active() && !warn_state(), "Abschalten beendet die Warnung"); link(1);
		fresh(); { unsigned l = wlan_losses(); rebooting = 1; cfg.warn = 1; link(0); sec(100); EXPECT(!warn_state() && wlan_losses() == l, "eigener Neustart ist kein Abbruch"); rebooting = 0; } link(1); }
	fresh(); cfg.warn = 1; for (int i = 0; i < 3; i++) { link(0); sec(3); link(1); sec(3); } EXPECT(warn_state() == WARN_JAM, "Stoerung"); button_ends(); sec(300); ha = 1; { int bad = 0; for (int d = 0; d < 60 * 24; d++) { sec(3600); ha = 1; bad += warn_state() != 0; } EXPECT(!bad, "zwei Monate Ruhe, Uhr laeuft ueber: alte Abbrueche zaehlen nicht wieder"); }
	/* Taster ohne Home Assistant */
	{ cfg.warn = 0; cfg.btn_stop = 0; cfg.btn_light = 0; link(1); sec(300); siren_start("gong", 600, 60); EXPECT(!button_ends() && siren_active(), "Taster beendet den Ton nur, wenn es eingestellt ist"); cfg.btn_stop = 1; EXPECT(button_ends() && !siren_active(), "  dann beim Druecken, und meldet nichts"); EXPECT(!button_ends(), "  der naechste Druck ist wieder ein normaler");
	  led_state = (struct led_state){ .on = 0, .bri = 80, .r = 255, .g = 10 }; button_press(1); EXPECT(!applied && !strcmp(event, "single"), "Licht: nur, wenn es eingestellt ist"); cfg.btn_light = 1; event[0] = 0; changed_ = 0; button_press(1); EXPECT(led_state.on && applied == 1 && changed_ == 1 && led_state.bri == 80 && led_state.g == 10 && !strcmp(event, "single"), "  ein, mit der letzten Farbe, Home Assistant erfaehrt beides"); button_press(1); EXPECT(!led_state.on && applied == 2, "  aus");
	  button_press(2); button_press(3); EXPECT(!led_state.on && applied == 2 && !strcmp(event, "double"), "  doppelt schaltet nicht"); led_state = (struct led_state){ 0 }; button_press(1); EXPECT(led_state.on && led_state.bri == 255 && led_state.r == 255 && led_state.g == 255 && led_state.b == 255, "  nie benutzt: weiss und voll statt unsichtbar");
	  cfg.warn = 1; cfg.warn_sec = 600; fresh(); link(0); sec(70); EXPECT(warn_led && siren_active() && button_ends() && !siren_active(), "Warnung mit Ton: ein Druck beendet beides"); sec(5); EXPECT(!warn_led, "  Licht aus"); link(1); ha = 1; cfg.warn = 0; sec(60); }
	/* der Wecker geht vor */
	{ cfg.btn_stop = 0; wake_press = 1; siren_start("clock", 600, 60); EXPECT(button_ends() && siren_active(), "Taste gehoert dem Wecker, auch wenn sie sonst keinen Ton beendet"); wake_press = 0; EXPECT(!button_ends(), "  danach wieder den anderen"); cfg.btn_stop = 1; siren_stop(); wake_steps = 0; sec(10); EXPECT(wake_steps == 10, "  er laeuft einmal je Sekunde");
	  cfg.warn = 1; cfg.warn_sec = 600; fresh(); link(0); sec(70); EXPECT(warn_led && siren_active(), "Warnung mit Ton"); siren_start("clock", 600, 60); wake_st = WAKE_RING; button_ends(); siren_start("clock", 600, 60); seen = 1; sec(5); EXPECT(!warn_led && siren_active(), "  der Wecker klingelt inzwischen: Ende der Warnung laesst ihn in Ruhe"); wake_st = 0; siren_stop(); cfg.warn = 0; link(1); sec(300); }
	/* Nacht mit abgeglichenem Sensor: Rohwert 100 = 500 lx */
	{ cfg.night = 1; cfg.lux_raw = 100; cfg.lux_ref = 500; cfg.night_lx = 50; room = 100; ring = 0; sec(40); EXPECT(!night_active(), "Abgleich: 500 lx sind Tag"); room = 9; sec(35); EXPECT(night_active(), "  45 lx sind Nacht, Grenze 50 lx"); room = 30; sec(35); EXPECT(!night_active(), "  150 lx sind Tag"); cfg.lux_raw = cfg.lux_ref = 0; cfg.night = 0; }
	/* Taktgeber fuer die Pin-Suche */
	printf(fails ? "%d FEHLER\n" : "ALLE TESTS OK\n", fails); return fails != 0;
}
