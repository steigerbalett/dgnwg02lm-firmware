/* guard.c, update.c und Teile von rescue.c, led.c fuer Tests, die nur die Weboberflaeche brauchen */
static char sig_color[24], sig_fx[24], upd_last[8]; static int sig_sec, sig_bri, why_note, upd_pct = -1;
int led_signal(const char *c, const char *f, int s, int b) { snprintf(sig_color, 24, "%s", c); snprintf(sig_fx, 24, "%s", f); sig_sec = s; sig_bri = b; return !strcmp(c, "quark") ? -1 : 0; }
void restart_note(int w) { why_note = w; } const char *start_reason(void) { return "Strom eingeschaltet"; }
int wlan_rssi(void) { return -61; } unsigned wlan_losses(void) { return 2; } int night_active(void) { return 1; } int warn_state(void) { return 0; } void setup_used(void) {}
const char *update_url(int w) { return w ? cfg.upd_zb : cfg.upd_url[0] ? cfg.upd_url : cfg.upd_git ? "git" : ""; } const char *update_repo(void) { return "test/repo"; } const char *update_notes(int w) { return !w && cfg.upd_git ? "https://github.com/test/repo/releases/tag/v9.9.9" : ""; } int update_available(int w) { return update_url(w)[0] != 0; } const char *update_latest(int w) { return w ? "26.10.0.9" : "9.9.9"; } const char *update_result(int w) { return w ? "Version 26.10.0.9 gefunden" : "Version 9.9.9 gefunden"; }
static int upd_which = -1; int update_percent(int w) { return w == upd_which ? upd_pct : -1; } int update_busy(void) { return upd_pct >= 0; }
void update_check(int w) { sprintf(upd_last, "check%d", w); } void update_install(int w) { if (update_url(w)[0] && !update_busy()) { sprintf(upd_last, "inst%d", w); upd_pct = 0; upd_which = w; } } void update_changed(int w) { sprintf(upd_last, "new%d", w); }
volatile int lux_smooth = 42, lux_adc[2]; static int ring_lit; int led_lit(void) { return ring_lit; } int lux_cal(int raw) { return raw < 0 || !cfg.lux_raw || !cfg.lux_ref ? raw : raw * cfg.lux_ref / cfg.lux_raw; } void cfg_lux(int raw, int ref) { int ok = ref > 0 && raw >= LUX_LOW && raw <= LUX_HIGH; cfg.lux_raw = ok ? raw : 0; cfg.lux_ref = ok ? ref : 0; }
static int factory; void cfg_factory(void) { factory++; }
static int wake_try_ = -1, wake_ch, wake_st; void wake_changed(void) { wake_ch++; } void wake_try(int on) { wake_try_ = on; } int wake_state(void) { return wake_st; } uint32_t wake_next(void) { return cfg.wk_on; }
static int servers; int clock_zone(const char *z) { if (z[0] == 'x') return -1; strcpy(cfg.tz, z); return 0; } void clock_server(void) { servers++; }
