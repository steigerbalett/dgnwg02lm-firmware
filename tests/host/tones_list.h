/* Tonliste fuer sim.c und den MQTT-Test (test_audio.c prueft das Original) */
const struct tone siren_tones[TONES] = {
	{ "alarm", "Alarm" },
	{ "fire", "Feuer" },
	{ "sweep", "Sirene" },
	{ "yelp", "Schnelle Sirene" },
	{ "hilo", "Martinshorn" },
	{ "airraid", "Luftalarm" },
	{ "beep", "Piepton" },
	{ "clock", "Wecker" },
	{ "doorbell", "T\303\274rklingel" },
	{ "knock", "T\303\274rklopfen" },
	{ "gong", "Gong" },
	{ "reminder", "Erinnerung" },
	{ "ok", "Best\303\244tigung" },
	{ "error", "Fehler" },
};
int siren_find(const char *s) { int i; for (i = 0; i < TONES; i++) if (!strcmp(s, siren_tones[i].key) || !strcmp(s, siren_tones[i].name)) return i; i = snd_find(s); return i < 0 ? -1 : TONES + i; }
