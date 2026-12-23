/* Effektliste fuer Tests ohne led.c (test_led.c prueft das Original) */
const struct led_effect led_effects[] = { { "steady", "Dauerlicht" }, { "blink", "Blinken" }, { "fast", "Schnelles Blinken" }, { "flash", "Flash" }, { "pulse", "Pulsieren" }, { "sos", "SOS" }, { NULL, NULL } };
int led_effect_find(const char *s) { for (int i = 0; led_effects[i].key; i++) if (!strcmp(s, led_effects[i].key) || english_is(s, led_effects[i].name)) return i; return -1; }
void led_effect_set(const char *s) { int r = english_is(s, LED_RAINBOW_NAME), fx = r ? 0 : led_effect_find(s); if (fx >= 0) { led_state.rainbow = r; led_state.fx = fx; } }
const char *led_effect_name(void) { return led_state.rainbow ? LED_RAINBOW_NAME : led_effects[led_state.fx].name; }
