/* Texte fuer Home Assistant: echte english.c mit der echten Tabelle. */
#include <stdio.h>
#include <string.h>
#include "dgw.h"
static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); } else printf("ok:   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static void is(const char *de, const char *en) { char b[200]; EXPECT(english(de, b, sizeof(b)) == b && !strcmp(b, en), "%s = %s", de, b); }
int main(void) {
	is("Feuer", "Fire"); is("T\303\274rklopfen", "Knock on the door"); is("Montag bis Freitag", "Monday to Friday"); is("Strom eingeschaltet", "power turned on");
	is("Gong", "Gong"); is("", ""); is("0.9.6", "0.9.6"); is("26.10.0.2 (aktuell)", "26.10.0.2 (up to date)"); is("26.10.0.1, neuer ist 26.10.0.2", "26.10.0.1, newer is 26.10.0.2"); is("Version 0.9.4 gefunden", "Version 0.9.4 found");
	is("Schreiben bei 0x000200 fehlgeschlagen", "writing at 0x000200 failed"); is("Schreiben am Ende fehlgeschlagen", "writing at the end failed");
	/* Werte, die selbst Texte sind */
	is("JN5169 geschrieben und geprueft (155000 Bytes). Der Router laeuft", "JN5169 written and checked (155000 bytes). The router is running");
	is("Zigbee-Chip meldet sich nicht im Programmiermodus: keine Antwort (Code -1)", "The Zigbee chip does not answer in programming mode: no answer (code -1)");
	is("https-Verbindung zu 192.168.1.10 scheitert (Code 62)", "https connection to 192.168.1.10 fails (code 62)");
	{ char b[24], all = 1; for (int n = 1; n <= (int)sizeof(b); n++) { memset(b, 'x', sizeof(b)); english("Version 0.9.4 gefunden", b, n); all &= (int)strlen(b) == (n - 1 < 19 ? n - 1 : 19) && !strncmp(b, "Version 0.9.4 found", n - 1); english("ein unbekannter Text", b, n); all &= (int)strlen(b) == (n - 1 < 20 ? n - 1 : 20); } EXPECT(all, "kurzer Platz: abgeschnitten, nicht darueber hinaus"); }
	EXPECT(english_is("Fire", "Feuer") && english_is("Feuer", "Feuer") && !english_is("fire", "Feuer") && !english_is("", "Feuer"), "beide Sprachen gelten");
	return fails > 0; }
