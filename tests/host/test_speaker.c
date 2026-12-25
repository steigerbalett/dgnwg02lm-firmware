/* Anpassung an den kleinen Lautsprecher: echte speaker.c mit Sinustoenen, Rauschen und Spruengen. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dgw.h"
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define N (SND_RATE / 64 * 64)
static int16_t in[2 * N], out[2 * N];
static int top(const int16_t *s, int n) { int m = 0; for (int i = 0; i < n; i++) if (abs(s[i]) > m) m = abs(s[i]); return m; }
/* Verstaerkung in dB nach dem Einschwingen */
static double level(int hz, int amp) { speaker_reset(); for (int i = 0; i < N; i++) out[i] = in[i] = (int16_t)lround(amp * sin(2 * M_PI * hz * i / SND_RATE)); speaker_shape(out, N);
	double a = 0, b = 0; for (int i = N / 2; i < N; i++) { a += (double)in[i] * in[i]; b += (double)out[i] * out[i]; } return 10 * log10(b / a); }
int main(void) {
	EXPECT(level(1000, 3000) > 5.9 && level(1000, 3000) < 6.1 && level(5000, 3000) > 5.9, "leise: 6 dB lauter (%.2f bei 1000 Hz, %.2f bei 5000 Hz)", level(1000, 3000), level(5000, 3000));
	EXPECT(fabs(level(300, 3000) - 3) < 0.2 && level(150, 3000) < -17 && level(75, 3000) < -40, "Bass weg: %.1f dB bei 300 Hz, %.1f bei 150, %.1f bei 75", level(300, 3000), level(150, 3000), level(75, 3000));
	EXPECT(fabs(level(1000, 32767) + 0.2) < 0.1, "voll ausgesteuert: bleibt, wie es ist (%.2f dB)", level(1000, 32767));
	speaker_reset(); for (int i = 0; i < N; i++) out[i] = 20000; speaker_shape(out, N); EXPECT(!top(out + N / 2, N / 2), "Gleichspannung kommt nicht durch");
	speaker_reset(); memset(out, 0, sizeof(out)); speaker_shape(out, N); EXPECT(!top(out, N), "Stille bleibt still");
	/* nach dem Ende kein Restton: Rundungsfehler im Filter duerfen nicht weiterschwingen */
	speaker_reset(); for (int i = 0; i < 2 * N; i++) out[i] = i < N ? (int16_t)(20000 * sin(i * 0.1)) : 0; speaker_shape(out, 2 * N); EXPECT(!top(out + N + N / 2, N / 2), "nach dem Ton: Stille");
	/* von leise auf laut: nichts ueber der Grenze, auch nicht beim ersten lauten Wert; danach wieder lauter */
	speaker_reset(); for (int i = 0; i < 2 * N; i++) in[i] = out[i] = (int16_t)lround((i >= 63 * 174 && i < 63 * 350 ? 32000 : 1500) * sin(2 * M_PI * 700 * i / SND_RATE)); speaker_shape(out, 2 * N);
	int before = top(out + N / 4, 2000), loud = top(out, 2 * N), after = top(out + 2 * N - 2000, 2000), jump = 0; for (int i = 1; i < 2 * N; i++) if (abs(out[i] - out[i - 1]) > jump) jump = abs(out[i] - out[i - 1]);
	EXPECT(before > 2950 && before < 3050 && loud <= 32000 && loud > 31000 && after > 2900 && jump < 32000 * 2 * M_PI * 700 / SND_RATE * 1.3, "leise %d, laut %d, wieder leise %d, groesster Sprung %d", before, loud, after, jump);
	/* Haertetest: Rauschen und Rechteck mit vollem Pegel, nie ueber der Grenze */
	{ unsigned r = 1; int m = 0; speaker_reset(); for (int k = 0; k < 40; k++) { for (int i = 0; i < N; i++) { r = r * 1664525 + 1013904223; out[i] = k % 4 == 0 ? (int16_t)(r >> 16) : k % 4 == 1 ? (i / (k + 1) % 2 ? 32767 : -32768) : k % 4 == 2 ? (int16_t)(r >> 16) / 64 : 0; } speaker_shape(out, N); if (top(out, N) > m) m = top(out, N); }
	  EXPECT(m <= 32000 && m > 30000, "Rauschen und Rechteck: Spitze %d", m); }
	/* in Bloecken wie in audio.c kommt dasselbe heraus wie am Stueck */
	{ static int16_t one[N], many[N]; for (int i = 0; i < N; i++) one[i] = many[i] = (int16_t)(9000 * sin(i * 0.2) + 9000 * sin(i * 0.031)); speaker_reset(); speaker_shape(one, N); speaker_reset(); for (int i = 0; i < N; i += 64) speaker_shape(many + i, 64); EXPECT(!memcmp(one, many, sizeof(one)), "gleich in jeder Blockgroesse"); }
	printf("%s\n", fails ? "FEHLER" : "ALLE LAUTSPRECHER-TESTS OK"); return fails != 0; }
