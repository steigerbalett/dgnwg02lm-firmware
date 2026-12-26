/* Settings stored in the PSM partition, module "dgw" */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "dgw.h"

#define MOD "dgw"

struct dgw_cfg cfg;

static void get_str(const char *key, char *out, int len, const char *def)
{
	if (psm_get_single(MOD, key, out, len) < 0 || !out[0])
		strncpy(out, def, len - 1);
	out[len - 1] = 0;
}

static int get_int(const char *key, int def)
{
	char buf[16];

	if (psm_get_single(MOD, key, buf, sizeof(buf)) < 0 || !buf[0])
		return def;
	return atoi(buf);
}

static os_mutex_t put_mutex;

/* A power cut during a write can cost the value that is just being written, so
 * only what has really changed is written. That also spares the flash. */
static int put(const char *key, const char *v)
{
	static char old[CFG_URL];
	int rc;

	os_mutex_get(&put_mutex, OS_WAIT_FOREVER);
	if (psm_get_single(MOD, key, old, sizeof(old)) < 0)
		old[0] = 0;
	rc = strcmp(old, v) ? psm_set_single(MOD, key, v) : 0;
	os_mutex_put(&put_mutex);
	return rc;
}

static void set_int(const char *key, int v)
{
	char buf[16];

	snprintf(buf, sizeof(buf), "%d", v);
	put(key, buf);
}

/* key of the connection to Home Assistant, 64 hex digits */
static void get_key(void)
{
	char h[65], two[3] = "";
	int i;

	get_str("api_key", h, sizeof(h), "");
	if (strlen(h) != 64)
		return;
	for (i = 0; i < 32; i++) {
		memcpy(two, h + 2 * i, 2);
		cfg.api_key[i] = strtoul(two, NULL, 16);
	}
	cfg.api_key_set = 1;
}

/* NULL = no encryption any more; -1 = not stored */
int cfg_set_api_key(const uint8_t *key)
{
	char h[65] = "";
	int i;

	for (i = 0; key && i < 32; i++)
		snprintf(h + 2 * i, 3, "%02x", key[i]);
	if (put("api_key", h) != 0)
		return -1;
	cfg.api_key_set = 0;
	if (key) {
		memcpy(cfg.api_key, key, 32);
		cfg.api_key_set = 1;
	}
	return 0;
}

/* what a lux meter has shown for this raw value, only where that says something */
void cfg_lux(int raw, int ref)
{
	int ok = ref > 0 && ref <= LUX_REF && raw >= LUX_LOW && raw <= LUX_HIGH;

	cfg.lux_raw = ok ? raw : 0;
	cfg.lux_ref = ok ? ref : 0;
}

/* Up to 0.8.3 the limit was a raw value, or lux after a calibration. 10 was the
 * value to begin with, darker than the sensor can see. */
static int old_night(void)
{
	int old = get_int("night_lux", 10);

	if (old == 10)
		return 3;
	if (!cfg.lux_ref)
		old = lux_cal(old);
	return cfg_int(old, 1, LUX_REF);
}

void cfg_load(void)
{
	if (os_mutex_create(&put_mutex, "cfg", OS_MUTEX_INHERIT) != WM_SUCCESS)
		wmprintf("[cfg] keine Sperre\r\n");
	memset(&cfg, 0, sizeof(cfg));
	get_str("mqtt_host", cfg.mqtt_host, CFG_STR, "");
	cfg.mqtt_port = get_int("mqtt_port", 1883);
	get_str("mqtt_user", cfg.mqtt_user, CFG_STR, "");
	get_str("mqtt_pass", cfg.mqtt_pass, CFG_STR, "");
	get_str("web_pass", cfg.web_pass, CFG_STR, "");
	get_str("hostname", cfg.hostname, CFG_HOST, "");
	get_str("dev_name", cfg.dev_name, CFG_NAME, "");
	/* only read: very old versions could swap red and blue */
	cfg.led_order = get_int("led_rgb_ord", 1);
	/* in very old versions 40 % of "volume" are the 100 % of today */
	cfg.volume = get_int("volume2", -1);
	if (cfg.volume < 0) {
		cfg.volume = get_int("volume", 24) * 5 / 2;
		if (cfg.volume > 100)
			cfg.volume = 100;
	}
	/* who already uses MQTT keeps it */
	cfg.ha_direct = get_int("ha_direct", cfg.mqtt_host[0] == 0) != 0;
	cfg.confirmed = get_int("confirmed", 0);
	cfg.setup_auto = get_int("setup_auto", 1) != 0;
	cfg.night = get_int("night", 0) != 0;
	cfg.night_led = get_int("night_led", 20);
	cfg.night_vol = get_int("night_vol", 40);
	cfg.warn = get_int("warn", 0) != 0;
	cfg.warn_wlan = get_int("warn_wlan", 60);
	cfg.warn_ha = get_int("warn_ha", 600);
	cfg.warn_sec = get_int("warn_sec", 10);
	get_str("warn_tone", cfg.warn_tone, sizeof(cfg.warn_tone), "alarm");
	cfg.upd_git = get_int("upd_git", 1) != 0;
	get_str("upd_url", cfg.upd_url, sizeof(cfg.upd_url), "");
	get_str("upd_zb", cfg.upd_zb, sizeof(cfg.upd_zb), "");
	cfg.btn_stop = get_int("btn_stop", 1) != 0;
	cfg.btn_light = get_int("btn_light", 0) != 0;
	cfg.lux_ref = get_int("lux_ref", 0);
	cfg.night_lx = get_int("night_lx", 0);
	if (cfg.night_lx <= 0)
		cfg.night_lx = old_night();
	cfg_lux(get_int("lux_raw", 0), cfg.lux_ref);
	get_str("tz", cfg.tz, sizeof(cfg.tz), "");
	get_str("ntp", cfg.ntp, sizeof(cfg.ntp), "");
	cfg.wk_on = get_int("wk_on", 0) != 0;
	cfg.wk_time = cfg_int(get_int("wk_time", 7 * 60), 0, 24 * 60 - 1);
	cfg.wk_days = get_int("wk_days", 0x3e) & 0x7f;
	get_str("wk_tone", cfg.wk_tone, sizeof(cfg.wk_tone), "clock");
	cfg.wk_vol = cfg_int(get_int("wk_vol", 60), 0, 100);
	cfg.wk_light = cfg_int(get_int("wk_light", 15), 0, WAKE_LIGHT);
	cfg.wk_snooze = cfg_int(get_int("wk_snooze", 0), 0, WAKE_SNOOZE);
	cfg.wk_from = get_int("wk_from", 0);
	cfg.zb_dbm = cfg_int(get_int("zb_dbm", JN_DBM_MAX), JN_DBM_MIN,
			     JN_DBM_MAX);
	get_key();
	if (cfg.mqtt_port <= 0 || cfg.mqtt_port > 65535)
		cfg.mqtt_port = 1883;
	if (cfg.volume < 0 || cfg.volume > 100)
		cfg.volume = 60;
}

void cfg_wake(void)
{
	set_int("wk_on", cfg.wk_on);
	set_int("wk_time", cfg.wk_time);
	set_int("wk_days", cfg.wk_days);
	put("wk_tone", cfg.wk_tone);
	set_int("wk_vol", cfg.wk_vol);
	set_int("wk_light", cfg.wk_light);
	set_int("wk_snooze", cfg.wk_snooze);
}

void cfg_wake_from(uint32_t t)
{
	cfg.wk_from = t;
	set_int("wk_from", t);
}

void cfg_save(void)
{
	cfg_wake();
	put("ntp", cfg.ntp);
	put("mqtt_host", cfg.mqtt_host);
	set_int("mqtt_port", cfg.mqtt_port);
	put("mqtt_user", cfg.mqtt_user);
	put("mqtt_pass", cfg.mqtt_pass);
	put("web_pass", cfg.web_pass);
	put("hostname", cfg.hostname);
	put("dev_name", cfg.dev_name);
	set_int("volume2", cfg.volume);
	set_int("ha_direct", cfg.ha_direct);
	set_int("setup_auto", cfg.setup_auto);
	set_int("night", cfg.night);
	set_int("night_lx", cfg.night_lx);
	set_int("night_led", cfg.night_led);
	set_int("night_vol", cfg.night_vol);
	set_int("warn", cfg.warn);
	set_int("warn_wlan", cfg.warn_wlan);
	set_int("warn_ha", cfg.warn_ha);
	set_int("warn_sec", cfg.warn_sec);
	put("warn_tone", cfg.warn_tone);
	set_int("upd_git", cfg.upd_git);
	put("upd_url", cfg.upd_url);
	put("upd_zb", cfg.upd_zb);
	set_int("btn_stop", cfg.btn_stop);
	set_int("btn_light", cfg.btn_light);
	set_int("lux_raw", cfg.lux_raw);
	set_int("lux_ref", cfg.lux_ref);
	set_int("zb_dbm", cfg.zb_dbm);
}

/* An empty value counts as not set. What belongs to the hardware or to the
 * change between the two banks stays, the WLAN is not in this module. */
void cfg_factory(void)
{
	static const char *const keys[] = {
		"mqtt_host", "mqtt_port", "mqtt_user", "mqtt_pass", "web_pass",
		"hostname", "volume", "volume2", "ha_direct", "setup_auto",
		"night", "night_lux", "night_led", "night_vol", "warn",
		"warn_wlan", "warn_ha", "warn_sec", "warn_tone", "upd_url",
		"upd_zb", "btn_stop", "btn_light", "lux_raw", "lux_ref",
		"api_key", "led", "tz", "night_lx", "upd_git", "ntp", "wk_on",
		"wk_time", "wk_days", "wk_tone", "wk_vol", "wk_light",
		"wk_snooze", "wk_from", "zb_dbm", "dev_name" };
	unsigned i;

	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		put(keys[i], "");
}

void cfg_set_volume(int v)
{
	if (v == cfg.volume)
		return;
	cfg.volume = v;
	set_int("volume2", v);
}

void cfg_set_zb_dbm(int v)
{
	cfg.zb_dbm = cfg_int(v, JN_DBM_MIN, JN_DBM_MAX);
	set_int("zb_dbm", cfg.zb_dbm);
}

void cfg_set_confirmed(int v)
{
	cfg.confirmed = v;
	set_int("confirmed", v);
}
