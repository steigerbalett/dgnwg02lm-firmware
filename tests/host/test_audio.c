/* Tonausgabe: echte audio.c gegen einen nachgebauten DMA-Kanal. Registeradressen werden eingeblendet (mmap). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/mman.h>
#include "../../app/src/audio.c"
static unsigned long now; unsigned long host_ms(void) { return now; } void os_thread_sleep(unsigned long t) { now += t ? t : 1; }
struct dgw_cfg cfg = { .volume = 60, .night_vol = 40 }; static int dark; int night_percent(int p) { return dark ? p : 100; } struct led_state led_state; static int leds; void led_set_rgb(uint8_t r, uint8_t g, uint8_t b) { leds++; } void led_apply(void) {} void led_status(int m) {} void ha_state_changed(void) {} void stream_stop(void) {} static int st_left, st_closed; int stream_read(int16_t *o, int n) { if (st_left <= 0) return -1; for (int i = 0; i < n; i++) { o[i] = st_left > 0 ? (int16_t)(20000 * sin(2 * M_PI * 1000 * st_left / SND_RATE)) : 0; st_left--; } return 0; } void stream_closed(void) { st_closed++; }
void GPIO_PinMuxFun(int p, int f) {} void GPIO_SetPinDir(int p, int d) {} void GPIO_WritePinOutput(int p, int l) {} int GPIO_ReadPinLevel(int p) { return 0; }
int ref_on = 1, src_sel, freeze0; int CLK_GetClkStatus(int c) { return c == CLK_REFCLK_AUD ? ref_on : 1; } void CLK_RC32MEnable(void) {}
static CLK_AupllConfig_Type pll; void CLK_AupllDisable(void) {} void CLK_AupllEnable(CLK_AupllConfig_Type *c) { pll = *c; } void CLK_RefClkEnable(int s) {} void CLK_AupllRefClkSrc(int s) { src_sel = s; } void CLK_ModuleClkEnable(int m) {} void CLK_SSPClkSrc(int i, int s) {}
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { return 0; }
int os_semaphore_create(os_semaphore_t *s, const char *n) { return 0; } int os_semaphore_get(os_semaphore_t *s, unsigned long w) { return 0; } int os_semaphore_put(os_semaphore_t *s) { return 0; }
static mdev_t ch; static int opened, busy_ch, overlap, wrong, fail_waits; static int16_t pcmout[FS * 5]; static int np; static const uint32_t *cur;
int dma_drv_init(void) { return 0; } mdev_t *dma_drv_open(void) { opened++; return &ch; } int dma_drv_close(mdev_t *d) { opened--; busy_ch = 0; return 0; }
int dma_drv_transfer(mdev_t *d, dma_config_t *c) { if (busy_ch) overlap++; busy_ch = 1; cur = (const uint32_t *)(uintptr_t)c->dma_cfg.srcDmaAddr;
	if (c->dma_cfg.destDmaAddr != 0x460D0010 || c->dma_cfg.transfLength != 4096 || c->perDmaInter != 13 || !(SSCR0 & 0x80) || !(SSCR1 & 0x200000)) wrong++;
	return 0; }
/* der Block wird erst beim Fertigmelden gelesen: ein zu frueh ueberschriebener Puffer faellt auf */
int dma_drv_wait_for_transfer_complete(mdev_t *d, uint32_t t) { if (fail_waits) { fail_waits--; now += t; return -1; } busy_ch = 0; { static int us; if (src_sel == CLK_REFCLK_AUD && !ref_on) { if (freeze0) { now += t; return -1; } us += 5805; } else us += 11610; now += us / 1000; us %= 1000; }
	for (int i = 0; i < FRAMES; i++) { if (cur[2 * i] != cur[2 * i + 1] || cur[2 * i] & 0xffff) wrong++; if (np < FS * 5) pcmout[np++] = (int16_t)(cur[2 * i] >> 16); } return 0; }
/* eigener Ton: 1000 Hz, 0,5 s */
struct own_tone own_tones[SND_SLOTS]; static int bad_read; int snd_find(const char *n) { for (int i = 0; i < SND_SLOTS; i++) if (own_tones[i].samples && !strcmp(n, own_tones[i].name)) return i; return -1; }
int snd_read(int s, uint32_t pos, int16_t *o, int n) { if (bad_read) return -1; if (pos + n > own_tones[s].samples) wrong++; for (int i = 0; i < n; i++) o[i] = (int16_t)(32767 * sin(2 * M_PI * 1000 * (pos + i) / SND_RATE)); return 0; }
static void sel(const char *n) { tone_no = siren_find(n); }
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static double freq(int from, int n) { int z = 0; for (int i = from + 1; i < from + n; i++) z += pcmout[i - 1] < 0 && pcmout[i] >= 0; return (double)z * FS / n; }
/* die Filter von speaker.c, hier mit Fliesskommazahlen und 11025 Hz: zweimal Hochpass, Senke, Hoehen */
static void shaped(double *w, int n) { static const struct { char kind; double hz, q, db; } s[4] = { { 'b', 360, 0.5411961, 0 }, { 'b', 360, 1.3065630, 0 }, { 'p', 900, 0.9, -4 }, { 'h', 2200, 0.7071, 4 } };
	for (int k = 0; k < 4; k++) { double o = 2 * M_PI * s[k].hz / 11025, al = sin(o) / 2 / s[k].q, c = cos(o), A = pow(10, s[k].db / 40), r = 2 * sqrt(A) * al, b[3], a[3], x1 = 0, x2 = 0, y1 = 0, y2 = 0;
	  if (s[k].kind == 'b') { b[0] = b[2] = (1 + c) / 2; b[1] = -1 - c; a[0] = 1 + al; a[1] = -2 * c; a[2] = 1 - al; } else if (s[k].kind == 'p') { b[0] = 1 + al * A; b[1] = a[1] = -2 * c; b[2] = 1 - al * A; a[0] = 1 + al / A; a[2] = 1 - al / A; }
	  else { b[0] = A * (A + 1 + (A - 1) * c + r); b[1] = -2 * A * (A - 1 + (A + 1) * c); b[2] = A * (A + 1 + (A - 1) * c - r); a[0] = A + 1 - (A - 1) * c + r; a[1] = 2 * (A - 1 - (A + 1) * c); a[2] = A + 1 - (A - 1) * c - r; }
	  for (int i = 0; i < n; i++) { double x = w[i], y = (b[0] * x + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2) / a[0]; x2 = x1; x1 = x; y2 = y1; y1 = y; w[i] = y; } } }
static int top(int from, int n) { int m = 0; for (int i = from; i < from + n; i++) if (abs(pcmout[i]) > m) m = abs(pcmout[i]); return m; }
int main(void) {
	uint32_t base[3] = { 0x460D0000, 0x480A0000, 0x48010000 };
	for (int i = 0; i < 3; i++) if (mmap((void *)(uintptr_t)base[i], 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return perror("mmap"), 1;
	audio_init(); EXPECT(!SSCR0 && prepare() == 0 && source == 0 && rate_ok(st_hz[0]), "Takt erst beim ersten Ton eingestellt, gemessen %d Hz", st_hz[0]);  np = 0;
	EXPECT(pll.refDiv == 10 && pll.fbDiv == 0x23 && pll.postDivPattern == 1 && pll.postDivModulo == 4 && pll.fract == 0x8208 && !pll.vcoClk_X2, "PLL wie bei Xiaomi fuer 44,1 kHz");
	EXPECT((SSCR0 & 0xC1D000BF) == 0x815000BF && !(SSCR1 & 0x03080003), "SSP1: 32 Bit, 2 Kanaele, eingeschaltet (SSCR0 %08x SSCR1 %08x)", SSCR0, SSCR1);
	sel("alarm"); tone_secs = 3; tone_vol = 60;
	int rc = play(), mx = 0; for (int i = 0; i < np; i++) if (abs(pcmout[i]) > mx) mx = abs(pcmout[i]);
	EXPECT(rc == 0 && np >= 3 * FS && np < 3 * FS + 2 * FRAMES + 1 && !overlap && !wrong && !busy_ch, "3 s Alarm: %d Werte, keine Ueberschneidung", np);
	EXPECT(fabs(freq(0, FS * 4 / 10) - 960) < 6 && fabs(freq(FS * 4 / 10, FS * 4 / 10) - 770) < 6, "Tonhoehe %.0f / %.0f Hz (960/770)", freq(0, FS * 4 / 10), freq(FS * 4 / 10, FS * 4 / 10));
	EXPECT(mx > 5900 && mx <= 6000 && !pcmout[np - 1], "Pegel %d bei 60 %%, endet mit Stille", mx);
	for (int t = 0; t < TONES; t++) { np = 0; sel(siren_tones[t].key); tone_secs = TONE_ONCE; uint32_t want = once_len(); rc = play(); long e = 0; mx = 0; int jump = 0; for (int i = 0; i < np; i++) { e += abs(pcmout[i]); if (abs(pcmout[i]) > mx) mx = abs(pcmout[i]); if (i && abs(pcmout[i] - pcmout[i - 1]) > 4000) jump++; }
	  EXPECT(rc == 0 && siren_find(siren_tones[t].name) == t && (np == FS * 5 || (np >= (int)want && np <= (int)want + 2 * FRAMES)) && e / np > (t == T_KNOCK ? 80 : 350) && mx <= 6000 && !jump && !wrong && (np == FS * 5 || !pcmout[want]), "Ton %s: %.1f s, Spitze %d, mittlerer Pegel %ld", siren_tones[t].key, want / (double)FS, mx, e / np); }
	np = 0; sel("gong"); play(); EXPECT(fabs(freq(200, FS / 2) - 784) < 3, "Gong beginnt mit g (%.0f Hz)", freq(200, FS / 2));
	np = 0; sel("T\303\274rklopfen"); tone_vol = 100; play(); { int hit = 0, at[4] = { 0 }, quiet = FS, big = 0; for (int i = 0; i < np; i++) { if (abs(pcmout[i]) > 3000) { if (quiet > FS / 20 && hit < 4) at[hit++] = i; quiet = 0; } else quiet++; big += abs(pcmout[i]) > 9900; }
	  EXPECT(hit == 2 && abs(at[1] - at[0] - FS * 23 / 100) < 50 && big < 3 && np >= FS * 13 / 10 && !pcmout[FS / 2] && !pcmout[np - 1], "Tuerklopfen: %d Schlaege, Abstand %d ms, dann Stille", hit, (at[1] - at[0]) * 10 / 441); }
	/* die Aufnahmen: was aus dem Lautsprecher kommt, gegen die Datei im Repo */
	for (int t = T_DOG; t <= T_ROOSTER; t++) { char p[60]; static int16_t w[30000]; snprintf(p, sizeof p, "../../app/sounds/%s.wav", siren_tones[t].key); FILE *f = fopen(p, "rb"); fseek(f, 44, SEEK_SET); int n = fread(w, 2, 30000, f); fclose(f); static double v[30000]; for (int i = 0; i < n; i++) v[i] = w[i] * 10000 / 32767.0; shaped(v, n); const struct record *r = record(t);
	  np = 0; tone_vol = 100; tone_secs = TONE_ONCE; tone_no = t; uint32_t want = once_len(); rc = play(); int pass = (r->samples + r->pause) * 4;
	  /* der Begrenzer regelt langsam, also wird in Stuecken von 23 ms verglichen, jedes mit seiner eigenen Lautstaerke. Um 140 Werte spaeter: Vorausschau und Rechnung */
	  double sum = 0, all = 0, lo = 99, hi = 0; int late = 140; for (int from = 0; from < (int)want; from += pass) for (int k = 0; k + 256 < n; k += 256) { double ab = 0, aa = 0, bb = 0; for (int i = k; i < k + 256; i++) { double a = v[i], b = pcmout[from + 4 * i + late]; ab += a * b; aa += a * a; bb += b * b; } if (aa < 256 * 300 * 300) continue; double g = sqrt(bb / aa); sum += ab / sqrt(aa * bb) * aa; all += aa; if (g < lo) lo = g; if (g > hi) hi = g; }
	  sum /= all; EXPECT(rc == 0 && n / 2 * 2 == (int)r->samples && sum > 0.99 && lo > 0.9 && hi > 2.2 && hi < 2.9 && want == (uint32_t)(t == T_DOG ? 2 : 1) * pass && !pcmout[pass - 40], "Aufnahme %s: %.2f s, dann %.2f s Pause, Aehnlichkeit %.3f, %.2f- bis %.2fmal so laut", siren_tones[t].key, r->samples * 4.0 / FS, r->pause * 4.0 / FS, sum, lo, hi); }
	{ /* Horn: der Grundton ist da, der Hoerer bekommt aber vor allem die Obertoene; ein- und ausgeschaltet wird ohne Knacken */
	  int m = 0, d = 0; for (uint32_t p = 0; p < 1u << 24; p += 997) if (abs(horn(p << 8)) > m) m = abs(horn(p << 8)); np = 0; tone_vol = 100; tone_secs = 4; sel("fire"); play(); for (int i = FS / 2 - 400; i < FS / 2 + 400; i++) if (abs(pcmout[i]) && i > FS / 2 + RAMP) d++; int at = top(FS - 5, 40), full = top(FS + RAMP, 400);
	  EXPECT(m > 32000 && m <= 32767 && !d && at < 2000 && full > 9900, "Horn ausgesteuert bis %d, Feuer: Einsatz mit %d, nach 5 ms %d", m, at, full); }
	run = 0; siren_start("rooster", 0, 50); EXPECT(!tone_secs, "  ohne Dauer nur einmal"); run = 0; siren_start("airraid", 0, 50); EXPECT(tone_no == T_ALARM && tone_secs == 60, "  frueherer Ton Luftalarm: Alarm"); run = stop_req = 0; tone_secs = TONE_ONCE;
	tone_vol = 60; { int d = 0, m1 = 0; for (uint32_t p = 0; p < 1u << 24; p += 997) { int w = (int)lround(32767 * sin(2 * M_PI * (p << 8) / 4294967296.0)), e = abs(sine(p << 8) - w); if (e > d) d = e; m1 += e; } EXPECT(d < 8, "Sinus auf %d von 32767 genau", d); }
	{ char b[40]; EXPECT(siren_find("Fire") == T_FIRE && siren_find("Feuer") == T_FIRE && siren_find("fire") == T_FIRE && siren_find("Feuerx") < 0 && !strcmp(siren_name(T_FIRE, b, sizeof(b)), "Fire"), "Feuer heisst in Home Assistant Fire, beide Namen gelten");
	  strcpy(own_tones[2].name, "Fire"); own_tones[2].samples = 9; EXPECT(siren_find("Fire") == TONES + 2 && siren_find("Feuer") == T_FIRE && !strcmp(siren_name(TONES + 2, b, sizeof(b)), "Fire"), "  ein eigener Ton, der schon so heisst, bleibt erreichbar"); }
	strcpy(own_tones[2].name, "Mein Ton"); own_tones[2].samples = SND_RATE / 2; tone_vol = 100; np = 0; mx = 0; sel("Mein Ton"); rc = play(); for (int i = 0; i < np; i++) if (abs(pcmout[i]) > mx) mx = abs(pcmout[i]);
	EXPECT(rc == 0 && tone_no == TONES + 2 && np >= FS / 2 && np <= FS / 2 + 2 * FRAMES && fabs(freq(100, FS / 2 - 400) - 1000) < 5 && mx > 9700 && mx <= 10000 && !wrong, "eigener Ton: 1x %d Werte, %.0f Hz, Spitze %d bei 100 %%", np, freq(100, FS / 2 - 400), mx);
	tone_secs = 2; np = 0; rc = play(); EXPECT(rc == 0 && np >= 2 * FS && fabs(freq(0, 2 * FS) - 1000) < 5 && !wrong, "eigener Ton wird 2 s lang wiederholt");
	bad_read = 1; np = 0; rc = play(); bad_read = 0; EXPECT(rc == 0 && st_flash > 0 && !top(0, np), "Lesefehler: Stille statt Absturz"); own_tones[2].samples = 0; np = 0; rc = play(); EXPECT(rc == 0 && !top(0, np), "waehrend des Spielens geloescht: Stille");
	siren_start("ok", 0, 50); EXPECT(tone_secs == 0 && tone_vol == 50, "Melodie ohne Dauer: einmal"); run = 0; siren_start("fire", 0, 50); EXPECT(tone_secs == 60, "Alarm ohne Dauer: 60 s"); run = 0; siren_start("gibtsnicht", 5, 50); EXPECT(tone_no == T_ALARM, "unbekannter Ton: Alarm"); run = 0; tone_secs = 3; sel("alarm");
	stop_req = 1; np = 0; EXPECT(play() == 0 && np == FRAMES, "Stopp vor dem Start: nur Stille"); stop_req = 0;
	fail_waits = 1; EXPECT(play() < 0, "DMA steht -> Fehler"); dma_shut(); EXPECT(play() == 0 && opened == 1, "danach neu geoeffnet und wieder ok");
	for (freeze0 = 0; freeze0 < 2; freeze0++) { ref_on = 0; source = -1; np = 0; sel("beep"); rc = play();
	  EXPECT(rc == 0 && source == 1 && src_sel == CLK_RC32M && pll.refDiv == 10 && pll.fbDiv == 42 && rate_ok(st_hz[1]) && !rate_ok(st_hz[0]) && rate_ok(audio_rate()), "kein WLAN-Takt (%d Hz): interne Quelle, %d Hz", st_hz[0], st_hz[1]); }
	ref_on = 1; source = -1; EXPECT(play() == 0 && source == 0 && !leds, "WLAN-Takt wieder da, Ton fasst das Licht nicht an");
	/* Ton aus dem Netz, Alarm geht danach weiter */
	st_left = SND_RATE; tone_no = TONE_STREAM; cfg.volume = 50; np = 0; rc = play(); EXPECT(rc == 0 && np >= FS && np <= FS + 3 * FRAMES && top(FS / 2, 4000) > 4850 && top(FS / 2, 4000) < 4950 && !pcmout[np - 1] && !wrong, "Netzton: %d Werte, Spitze nach Lautstaerke %d", np, top(FS / 2, 4000)); cfg.volume = 60;
	run = 0; siren_start("alarm", 30, 80); played = 10 * FS; run = 1; EXPECT(siren_active(), "Alarm laeuft"); audio_stream(1); EXPECT(tone_no == TONE_STREAM && resume.no == T_ALARM && resume.secs == 20 && resume.vol == 80 && siren_active(), "Ansage im Alarm: danach noch 20 s");
	audio_stream(1); EXPECT(resume.secs == 20, "zweite Ansage: Rest bleibt gemerkt"); siren_stop(); EXPECT(!resume.secs && stop_req && !siren_active(), "Stopp beendet auch den gemerkten Alarm"); run = stop_req = 0;
	siren_start("alarm", 30, 80); audio_stream(0); EXPECT(!resume.secs, "Musik beendet den Alarm"); run = 0; siren_start("gong", 0, 80); audio_stream(1); EXPECT(!resume.secs, "Melodie geht nach der Ansage nicht weiter"); run = 0;
	/* der Wecker wird lauter und geht nach jeder Ansage weiter */
	siren_wake("gong", 600, 80); EXPECT(rise == 60 * FS && tone_secs == 600 && tone_vol == 80 && siren_active(), "Wecker: 10 min lang, in der ersten Minute lauter"); played = 90 * FS; audio_stream(1); EXPECT(resume.secs == 510 && rise && siren_active(), "  Ansage: danach geht er weiter"); audio_stream(1); EXPECT(resume.secs == 510 && rise, "  auch nach zweien"); siren_stop(); run = stop_req = 0;
	siren_wake("weg", 600, 80); EXPECT(tone_no == T_CLOCK, "  geloeschter eigener Ton: Wecker"); audio_stream(0); EXPECT(!resume.secs && !rise, "  Musik beendet ihn"); run = 0; siren_wake("gong", 600, 80); siren_start("gong", 0, 50); EXPECT(!rise, "  anderer Ton: gleich in voller Lautstaerke"); run = stop_req = 0;
	{ sel("alarm"); tone_secs = 5; tone_vol = 100; rise = 4 * FS; np = 0; play(); int m[5] = { 0 }; for (int i = 0; i < 5 * FS; i++) if (abs(pcmout[i]) > m[i / FS]) m[i / FS] = abs(pcmout[i]); EXPECT(m[0] > 3000 && m[0] < 3400 && m[1] > 5200 && m[1] < 5600 && m[2] > 7500 && m[2] < 7900 && m[3] > 9700 && m[4] <= 10000 && m[4] > 9900, "  Spitzen je Sekunde %d, %d, %d, %d, %d", m[0], m[1], m[2], m[3], m[4]); rise = 0; }
	cfg.volume = 50; dark = 1; siren_start("gong", 0, -1); EXPECT(tone_vol == 20, "nachts: Melodie mit 40 %% der Lautstaerke"); run = 0; siren_start("alarm", 0, -1); EXPECT(tone_vol == 50, "  Alarm bleibt laut"); run = 0; siren_start("gong", 0, 70); EXPECT(tone_vol == 70, "  angegebene Lautstaerke gilt"); run = 0;
	st_left = SND_RATE; tone_no = TONE_STREAM; np = 0; play(); EXPECT(top(FS / 2, 4000) > 1930 && top(FS / 2, 4000) < 1980, "  Netzton leiser (%d)", top(FS / 2, 4000)); dark = 0; siren_start("gong", 0, -1); EXPECT(tone_vol == 50, "am Tag wieder normal"); run = 0;
	char d[900]; int l = audio_diag(d, sizeof d); EXPECT(l < 700, "Diagnose (%d Zeichen):\n%s", l, d);
	printf("%s\n", fails ? "FEHLER" : "ALLE TON-TESTS OK"); return fails != 0; }
