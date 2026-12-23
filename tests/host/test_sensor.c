/* Lichtsensor: echte sensor.c und luxtest.c an einem nachgebauten Wandler, von dunkel bis ueber seinen Bereich hinaus. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../app/src/sensor.c"
#include "../../app/src/lux.c"
#include "../../app/src/luxtest.c"
struct dgw_cfg cfg; static uint32_t now; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t; }
static mdev_t adc0; static int gain, next_gain = 1, is_open, opened_by, thread, wrong, no_adc, uv, n_open, seen, paused;	/* uv = Spannung am Pin in Mikrovolt */
int adc_drv_init(int id) { return 0; } void adc_modify_default_config(adc_cfg_param p, int v) { if (p == adcGainSel) next_gain = v; else wrong++; }
mdev_t *adc_drv_open(int id, int ch) { if (no_adc) return NULL; if (is_open) wrong++; is_open = 1; opened_by = thread; gain = next_gain; seen = 0; n_open++; return &adc0; }
int adc_drv_close(mdev_t *d) { if (!is_open || opened_by != thread) wrong++; is_open = 0; return 0; }	/* das macht nur der Thread, der geoeffnet hat, sonst startet das Gateway neu */
int adc_drv_result(mdev_t *d) { if (!is_open) wrong++; if (seen++ < 3) return 12345; long v = (long)uv * (1 << gain) / 2 * 32767 / 1200000 + seen % 21 - 10 - 15; return (v > 36000 ? 36000 : v) & 0xffff; }
void rnd_add(uint32_t v) {} void led_pause(int on) { paused += on; } void led_set_rgb(uint8_t r, uint8_t g, uint8_t b) {} void restart_note(int w) {} void reboot_later(int ms) {}
int psm_set_single(const char *m, const char *k, const char *v) { return 0; } int button_idle(void) { return 0; } void button_learn(int l, uint32_t t) {} int button_ends(void) { return 0; } void button_event(const char *t) {} void button_press(int n) {}
void alive(int w) {} void host_step(void) {} void guard_step(uint32_t t) {} void GPIO_PinMuxFun(int p, int f) {} void GPIO_SetPinDir(int p, int d) {} void GPIO_PinModeConfig(int p, int m) {} int GPIO_ReadPinLevel(int p) { return 0; }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
int main(void) {
	int last = 0, up = 1, off = 0, v;
	thread = 1; sensor_start(); EXPECT(!is_open, "der Thread, der startet, oeffnet den Wandler nicht"); thread = 2;
	uv = 0; v = read_lux(); EXPECT(v == 0 && lux_adc[1] < 0, "dunkel, Messwerte unter null: %d", v);
	uv = 6000; v = read_lux(); EXPECT(v == 11 || v == 12, "6 mV: %d", v);
	uv = 646500; v = read_lux(); EXPECT(v > 1285 && v < 1300, "0,65 V, ueber dem halben Bereich: %d (frueher 0)", v);
	for (uv = 0; uv <= 2400000; uv += 1000) { v = read_lux(); up &= v >= last - 3; if (abs(v - uv / 500) > 4) off++; last = v; }
	EXPECT(up && !off && last > 4700 && last <= LUX_TOP, "0 bis 2,4 V: steigt gleichmaessig bis %d", last);
	uv = 646500; wanted = 1; luxtest_run(); EXPECT(ready == 1 && !wanted && paused == 1, "Messreihe fertig");
	for (int i = 0; i < 3; i++) EXPECT(abs(m[i].sum / m[i].n - (17653 << i) / 2 + 15) < 12 && m[i].min < m[i].max && m[i].n > 100, "  Verstaerkung %d: %d bis %d", i, m[i].min, m[i].max);
	uv = 0; luxtest_run(); EXPECT(m[2].min < 0 && m[2].max < 0 && m[2].min > -30, "  im Dunkeln knapp unter null: %d bis %d", m[2].min, m[2].max);
	uv = 100000; v = read_lux(); EXPECT(abs(v - 200) < 3, "danach misst der Sensor weiter: %d", v);
	no_adc = 1; EXPECT(read_lux() == -1, "Wandler weg: kein Wert"); luxtest_run(); EXPECT(ready == -1, "  Messreihe meldet es"); no_adc = 0; is_open = 0; EXPECT(abs(read_lux() - 200) < 3, "  und wieder da");
	/* vorlaeufige Kennlinie: die gemessenen Paare, dazwischen steigend */
	{ static const int m_[][2] = { { 31, 0 }, { 421, 5 }, { 3427, 163 }, { 4124, 300 } }; int bad = 0, l = 0; for (int i = 0; i < 4; i++) bad += lux_cal(m_[i][0]) != m_[i][1]; for (int r = 0; r < 6000; r++) { v = lux_cal(r); bad += v < l || v > l + 1; l = v; } EXPECT(!bad && l == 500 && lux_cal(-1) == -1 && !lux_cal(0), "Kennlinie: 0, 5, 163 und 300 lx wie gemessen, hoechstens %d", l);
	  cfg.lux_raw = 3427; cfg.lux_ref = 326; EXPECT(lux_cal(3427) == 326 && lux_cal(421) == 10 && !lux_cal(31), "  Abgleich mit doppelt so vielen Lux: alles doppelt"); cfg.lux_ref = LUX_REF; cfg.lux_raw = LUX_LOW; EXPECT(lux_cal(LUX_TOP) == 17857142 || lux_cal(LUX_TOP) > 17000000, "  groesste Werte laufen nicht ueber: %d", lux_cal(LUX_TOP)); cfg.lux_raw = cfg.lux_ref = 0; }
	EXPECT(!wrong, "Wandler nie falsch benutzt, %d Mal geoeffnet", n_open);
	printf("%s\n", fails ? "FEHLER" : "ALLE LICHTSENSOR-TESTS OK"); return fails != 0; }
