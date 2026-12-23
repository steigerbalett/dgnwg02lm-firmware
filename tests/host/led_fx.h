/* Effektliste fuer Tests ohne led.c (test_led.c prueft das Original) */
const struct led_effect led_effects[] = { { "steady", "Dauerlicht" }, { "blink", "Blinken" }, { "fast", "Schnelles Blinken" }, { "flash", "Flash" }, { "pulse", "Pulsieren" }, { "sos", "SOS" }, { NULL, NULL } };
int led_effect_find(const char *s) { for (int i = 0; led_effects[i].key; i++) if (!strcmp(s, led_effects[i].key) || !strcmp(s, led_effects[i].name)) return i; return -1; }
