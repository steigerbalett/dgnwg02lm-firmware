/* LED-Effekte: echte led.c, der Thread laeuft auf einer nachgebauten Uhr. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include "../../app/src/led.c"
void alive(int who) {}
struct dgw_cfg cfg = { .led_order = 1 }; static int dark; int night_percent(int p) { return dark ? p : 100; }
static unsigned long now, stop_at; static jmp_buf out; unsigned long host_ms(void) { return now; }
void os_thread_sleep(unsigned long t) { now += t; if (now >= stop_at) longjmp(out, 1); }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
static mdev_t dev; static uint32_t duty[8]; static int starts, edges; static uint32_t minv, maxv;
int gpt_drv_init(int i) { return 0; } mdev_t *gpt_drv_open(int i) { return &dev; } int gpt_drv_set(mdev_t *d, uint32_t v) { return 0; }
int gpt_drv_pwm(mdev_t *d, int ch, uint32_t on, uint32_t off) { duty[ch] = on; return 0; } void gpt_drv_stop(mdev_t *d) {}
void gpt_drv_start(mdev_t *d) { static uint32_t last; starts++; if (!last != !duty[GPT_CH_3]) edges++; last = duty[GPT_CH_3]; if (last < minv) minv = last; if (last > maxv) maxv = last; }
static char psm_led[48] = ""; int psm_get_single(const char *m, const char *k, char *o, unsigned l) { if (!psm_led[0]) return -1; snprintf(o, l, "%s", psm_led); return 0; } int psm_set_single(const char *m, const char *k, const char *v) { snprintf(psm_led, sizeof(psm_led), "%s", v); return 0; }
void PMU_PowerOnVDDIO(int d) {} void GPIO_PinMuxFun(int p, int f) {} void CLK_GPTInternalClkSrc(int i, int s) {} void CLK_ModuleClkDivider(int m, int d) {}
/* led_main beginnt jedes Mal neu und weiss nicht, was der Ring gerade zeigt */
static void run_ms(unsigned long t) { apply_req = 1; stop_at = now + t; if (!setjmp(out)) led_main(NULL); }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static void fx(const char *n, unsigned long t) { led_state.fx = led_effect_find(n); led_apply(); run_ms(40); starts = edges = 0; minv = ~0u; maxv = 0; run_ms(t); }
int main(void) {
	led_init(); led_state = (struct led_state){ 1, 255, 255, 0, 0, 0 };
	fx("Dauerlicht", 10000); EXPECT(starts <= 1 && !edges && duty[GPT_CH_3] == PWM_PERIOD && !duty[GPT_CH_2] && !duty[GPT_CH_4], "Dauerlicht: rot, keine Unterbrechung");
	fx("blink", 10000); EXPECT(edges >= 39 && edges <= 41, "Blinken: %d Wechsel in 10 s", edges);
	fx("Schnelles Blinken", 12000); EXPECT(edges >= 99 && edges <= 101, "Schnelles Blinken: %d Wechsel in 12 s", edges);
	fx("flash", 10000); EXPECT(edges >= 19 && edges <= 21, "Flash: %d Wechsel in 10 s", edges);
	fx("pulse", 12000); EXPECT(!edges && minv < 1000 && maxv > 31000, "Pulsieren: weich zwischen %u und %u", minv, maxv);
	{ char m[80] = ""; int n = 0; for (uint32_t t = 0; t < 6800; ) { int v = led_effect_level(5, t + 10); uint32_t s = t; while (t < 6800 && led_effect_level(5, t + 10) == v) t += 200; m[n++] = v ? (t - s == 200 ? '.' : t - s == 600 ? '-' : '?') : (t - s == 200 ? ' ' : t - s == 600 ? '/' : '|'); }
	  EXPECT(!strcmp(m, ". . ./- - -/. . .|"), "SOS: %s", m); }
	led_state.fx = 0; led_state.r = 0; led_state.b = 255; led_state.bri = 128; led_apply(); run_ms(40); EXPECT(!duty[GPT_CH_3] && duty[GPT_CH_4] > 15000 && duty[GPT_CH_4] < 17000, "Farbe und Helligkeit getrennt vom Effekt");
	led_state.on = 0; led_state.fx = 1; led_apply(); run_ms(2000); EXPECT(!duty[GPT_CH_3] && !duty[GPT_CH_4], "aus bleibt aus, auch mit Effekt");
	led_status(3); starts = edges = 0; run_ms(4000); EXPECT(edges >= 7, "Fehleranzeige blinkt rot, wenn das Licht aus ist"); led_status(0); run_ms(100); EXPECT(!duty[GPT_CH_3], "danach wieder aus");
	{ uint8_t c[3], o[3]; int jump = 0, seen = 0; led_rainbow(0, o); for (uint32_t t = 0; t < 20000; t += 20) { led_rainbow(t, c); for (int i = 0; i < 3; i++) { if (abs(c[i] - o[i]) > 5) jump++; seen |= (c[i] == 255) << i; o[i] = c[i]; } if (c[0] + c[1] + c[2] < 255) jump++; } EXPECT(!jump && seen == 7, "Regenbogen: weicher Verlauf ueber alle Farben");
	  led_state = (struct led_state){ 1, 255, 255, 0, 0, 0, 1 }; led_apply(); run_ms(40); starts = 0; minv = ~0u; maxv = 0; run_ms(10000); EXPECT(starts > 300 && !minv && maxv == PWM_PERIOD, "Regenbogen auf dem Ring: %d Farbschritte in 10 s", starts);
	  led_state.fx = led_effect_find("blink"); led_apply(); run_ms(300); EXPECT(!duty[2] && !duty[3] && !duty[4], "Regenbogen laesst sich mit Blinken verbinden"); led_state.on = led_state.rainbow = 0; }
	led_state = (struct led_state){ 1, 90, 10, 20, 200, 2, 0 }; led_apply(); run_ms(1800);
	led_state = (struct led_state){ 0 }; led_restore();
	EXPECT(led_state.on && led_state.bri == 90 && led_state.r == 10 && led_state.g == 20 && led_state.b == 200 && led_state.fx == 2 && !led_state.rainbow, "Lichtzustand uebersteht einen Neustart (bri %d)", led_state.bri);
	psm_led[0] = 0; led_state = (struct led_state){ 0 }; led_restore(); EXPECT(!led_state.on && led_state.bri == 0, "ohne gespeicherten Zustand bleibt es, wie es ist");
	/* Signal: ein Licht fuer einige Sekunden, danach wie vorher */
	led_state = (struct led_state){ 1, 255, 0, 0, 255, 0, 0 }; led_apply(); run_ms(3000); char before[48]; strcpy(before, psm_led);
	EXPECT(!led_signal("rot", "", 0, -1), "Signal: rot, sonst nichts angegeben"); starts = edges = 0; run_ms(9900); EXPECT(edges >= 38 && edges <= 41 && !duty[GPT_CH_4], "  blinkt 10 s (%d Wechsel)", edges); run_ms(200);
	EXPECT(duty[GPT_CH_4] == PWM_PERIOD && !duty[GPT_CH_3] && led_state.on && led_state.b == 255, "  danach wieder das blaue Licht"); run_ms(3000); EXPECT(!strcmp(before, psm_led), "  nichts davon wird gespeichert");
	led_state.on = 0; led_apply(); run_ms(100); led_signal("#00ff80", "Dauerlicht", 3, 50); run_ms(100); EXPECT(duty[GPT_CH_2] > 15800 && duty[GPT_CH_2] < 16000 && duty[GPT_CH_4] > 7800 && duty[GPT_CH_4] < 8100 && !duty[GPT_CH_3], "Signal: #00ff80 mit 50 %%"); EXPECT(led_lit(), "  Ring gilt als an");
	run_ms(3000); EXPECT(!duty[2] && !duty[3] && !duty[4] && !led_state.on, "  danach wieder aus"); run_ms(3000); EXPECT(!led_lit(), "  und gilt als aus");
	for (const char **p = (const char *[]){ "gr\303\274n", "GRUEN", "Blau", "gelb", "orange", "hellblau", "violett", "lila", "rosa", "wei\303\237", "Weiss", "ff8800", "Regenbogen", "Red", "green", "blue", "yellow", "light blue", "purple", "pink", "white", "Rainbow", 0 }; *p; p++) if (led_signal(*p, "pulse", 1, 100)) { fails++; printf("FAIL: Farbe %s\n", *p); }
	EXPECT(led_signal("quark", "", 1, 1) < 0 && led_signal("#12345", "", 1, 1) < 0 && led_signal("#1234567", "", 1, 1) < 0 && led_signal("rot", "disco", 1, 1) < 0 && led_signal("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrst", "", 1, 1) < 0, "Unbekanntes abgelehnt");
	led_signal("Regenbogen", "Dauerlicht", 3600, 100); starts = 0; run_ms(10000); EXPECT(starts > 300, "Signal Regenbogen"); led_signal("", "", 0, 0); run_ms(100); EXPECT(!duty[2] && !duty[3] && !duty[4], "leere Farbe beendet das Signal");
	{ unsigned long keep = now; now = 4294967296UL - 5000; led_state.on = 0; led_signal("rot", "Dauerlicht", 10, 100); run_ms(9000); int on = duty[GPT_CH_3] > 0; run_ms(1200); EXPECT(on && !duty[GPT_CH_3], "Signal ueber den Zeitueberlauf nach 49,7 Tagen"); now = keep; }
	led_state = (struct led_state){ 1, 255, 0, 255, 0, 0, 0 }; led_warn(1); led_apply(); starts = edges = 0; run_ms(2400); EXPECT(edges >= 18 && !duty[GPT_CH_2], "Warnung blinkt rot ueber allem anderen"); led_warn(0); run_ms(100); EXPECT(duty[GPT_CH_2] == PWM_PERIOD, "  danach wieder gruen");
	/* Sonnenaufgang des Weckers */
	led_state.on = 0; led_apply(); led_wake(1); run_ms(100); EXPECT(duty[GPT_CH_3] == PWM_PERIOD / 255 && !duty[GPT_CH_2] && !duty[GPT_CH_4] && led_lit(), "Wecker: beginnt mit dem dunkelsten Rot"); { int bad = 0; uint32_t o[3] = { 0 }; for (int l = 1; l < 256; l++) { led_wake(l); run_ms(20); uint32_t c[3] = { duty[GPT_CH_3], duty[GPT_CH_2], duty[GPT_CH_4] }; for (int i = 0; i < 3; i++) { bad += c[i] < o[i] || c[i] - o[i] > 300; o[i] = c[i]; } bad += c[0] < c[1] || c[1] < c[2]; } EXPECT(!bad && o[0] == PWM_PERIOD && o[1] == PWM_PERIOD * 160 / 255 && o[2] == PWM_PERIOD * 70 / 255, "  wird ohne Spruenge warmweiss (%u, %u, %u)", o[0], o[1], o[2]); }
	led_state = (struct led_state){ 1, 255, 0, 0, 255, 0, 0 }; led_apply(); led_wake(20); run_ms(100); EXPECT(duty[GPT_CH_4] == PWM_PERIOD && duty[GPT_CH_3] == PWM_PERIOD * 20 / 255, "  macht ein eingeschaltetes Licht nicht dunkler"); led_signal("rot", "Dauerlicht", 1, 100); run_ms(100); EXPECT(!duty[GPT_CH_4], "  ein Signal geht vor"); run_ms(1200); led_wake(0); run_ms(100); EXPECT(!duty[GPT_CH_3] && duty[GPT_CH_4] == PWM_PERIOD, "  danach alles wie vorher"); led_status(1); led_state.on = 0; led_apply(); led_wake(100); run_ms(100); EXPECT(duty[GPT_CH_3] == PWM_PERIOD * 100 / 255, "  auch waehrend das WLAN verbindet"); led_wake(0); led_status(0); led_state = (struct led_state){ 1, 255, 0, 255, 0, 0, 0 }; led_apply(); run_ms(100);
	dark = 1; cfg.night_led = 20; run_ms(100); EXPECT(duty[GPT_CH_2] == PWM_PERIOD * 51 / 255, "nachts auf 20 %% gedimmt"); led_signal("rot", "Dauerlicht", 1, 100); run_ms(100); EXPECT(duty[GPT_CH_3] == PWM_PERIOD, "  ein Signal leuchtet auch nachts voll"); run_ms(1500); led_pause(1); run_ms(40); EXPECT(!duty[GPT_CH_2], "Pause fuer den Blick auf den Sensor"); led_pause(0); dark = 0; run_ms(100); EXPECT(duty[GPT_CH_2] == PWM_PERIOD, "am Tag wieder voll"); led_state.on = 0;
	for (const char **p = (const char *[]){ "Regenbogen", "Rainbow", 0 }; *p; p++) { led_effect_set("SOS"); int sos = led_state.fx; led_effect_set(*p); EXPECT(sos == 5 && led_state.rainbow && !led_state.fx && !strcmp(led_effect_name(), LED_RAINBOW_NAME), "Effekt %s", *p); }
	led_effect_set("Fast blink"); led_effect_set("disco"); EXPECT(!led_state.rainbow && led_state.fx == 2 && led_effect_find("Schnelles Blinken") == 2 && !strcmp(led_effect_name(), "Schnelles Blinken"), "Fast blink ist Schnelles Blinken, Unbekanntes aendert nichts"); led_state.fx = 0;
	EXPECT(led_effect_find("disco") < 0, "unbekannter Effekt abgelehnt");
	printf("%s\n", fails ? "FEHLER" : "ALLE LED-TESTS OK"); return fails != 0; }
