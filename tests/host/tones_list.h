/* Tonliste fuer sim.c und den MQTT-Test (test_audio.c prueft das Original) */
const struct tone siren_tones[TONES] = {
	{ "alarm", "Alarm" },
	{ "fire", "Feuer" },
	{ "sweep", "Sirene" },
	{ "yelp", "Schnelle Sirene" },
	{ "hilo", "Martinshorn" },
	{ "beep", "Piepton" },
	{ "clock", "Wecker" },
	{ "doorbell", "T\303\274rklingel" },
	{ "knock", "T\303\274rklopfen" },
	{ "dog", "Bellender Hund" },
	{ "rooster", "Kr\303\244hender Hahn" },
	{ "gong", "Gong" },
	{ "reminder", "Erinnerung" },
	{ "ok", "Best\303\244tigung" },
};
int siren_find(const char *s) { int i; for (i = 0; i < TONES; i++) if (!strcmp(s, siren_tones[i].key) || !strcmp(s, siren_tones[i].name)) return i; i = snd_find(s); if (i >= 0) return TONES + i; for (i = 0; i < TONES; i++) if (english_is(s, siren_tones[i].name)) return i; return -1; }
const char *siren_name(int no, char *o, int ol) { return no < TONES ? english(siren_tones[no].name, o, ol) : own_tones[no - TONES].name; }
