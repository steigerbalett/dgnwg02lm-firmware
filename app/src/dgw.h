/* Shared declarations of the DGNWG02LM firmware */
#ifndef DGW_H
#define DGW_H

#include <wmtypes.h>
#include <wm_os.h>
#include <wmstdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <flash.h>

#ifndef DGW_VERSION
#define DGW_VERSION "0.0.0"
#endif
/* DGW_MINI: the initial version, small, only WLAN setup and update */
#ifdef DGW_MINI
#define DGW_NAME DGW_VERSION " initial"
#else
#define DGW_NAME DGW_VERSION
#endif
#define DGW_MAKER "Xiaomi (Custom Firmware)"	/* device info in Home Assistant */

/* ---- SDK functions without public header in this SDK ---- */
int psm_get_single(const char *module, const char *variable, char *value,
		   unsigned max_len);
int psm_set_single(const char *module, const char *variable,
		   const char *value);
int app_network_ip_get(char *ipaddr);
int wlan_get_mac_address(uint8_t *dest);
void pm_reboot_soc(void);

struct partition_entry {
	uint8_t type;
	uint8_t device;
	char name[8];
	uint32_t start;
	uint32_t size;
	uint32_t gen_level;
};
int part_init(void);
struct partition_entry *part_get_active_partition_by_name(const char *name,
							   short *start_index);
struct partition_entry *part_get_passive_partition_by_name(const char *name,
							    short *start_index);
struct partition_entry *part_get_layout_by_name(const char *name,
						short *start_index);
void part_to_flash_desc(struct partition_entry *p, flash_desc_t *f);

/* ---- cfg.c ---- */
#define CFG_STR 64
#define CFG_URL 128
#define CFG_HOST 33		/* 32 characters */
#define CFG_NAME 41
#define DGW_PRODUCT "Xiaomi Gateway 2"
struct dgw_cfg {
	char mqtt_host[CFG_STR];
	int mqtt_port;
	char mqtt_user[CFG_STR];
	char mqtt_pass[CFG_STR];
	char web_pass[CFG_STR];
	int led_order;		/* 0 or 1, two hardware variants, read only */
	int volume;		/* 0..100 */
	int ha_direct;		/* 1 = Home Assistant connects itself (api.c),
				 * 0 = MQTT */
	uint8_t api_key[32];	/* encrypts the connection to Home Assistant */
	int api_key_set;
	int confirmed;		/* 1 = this firmware has connected once */
	int setup_auto;		/* setup WLAN when the home WLAN is gone */
	int night;		/* quieter in a dark room: */
	int night_lx;		/* below this value it is dark */
	int night_led;		/* percent of the brightness */
	int night_vol;		/* percent of the volume */
	int warn;		/* light and sound when WLAN or HA is gone: */
	int warn_wlan;		/* after so many seconds, */
	int warn_ha;
	int warn_sec;		/* length of the sound, 0 = light only */
	char warn_tone[24];
	char hostname[CFG_HOST];	/* "" = with the MAC address */
	char dev_name[CFG_NAME];	/* "" = DGW_PRODUCT */
	int upd_git;		/* looks for updates on GitHub */
	int btn_stop;		/* the button ends a running siren */
	int btn_light;		/* a short press switches the light */
	int lux_raw, lux_ref;	/* this raw value is so many lux, 0 = curve */
	char tz[CFG_STR];	/* time zone, set by Home Assistant */
	char ntp[CFG_STR];	/* tells the time without it, "" = the usual one */
	int wk_on;		/* alarm clock: */
	int wk_time;		/* minute of the day */
	int wk_days;		/* bit 0 = Sunday, 0 = only once */
	char wk_tone[24];
	int wk_vol;
	int wk_light;		/* so many minutes earlier the light starts */
	int wk_snooze;		/* minutes, 0 = the button ends it */
	uint32_t wk_from;	/* alarms before this time are over */
	int zb_dbm;		/* transmit power of the Zigbee chip */
	int zb_on;		/* 0 = the Zigbee chip is switched off */
};
extern struct dgw_cfg cfg;
void cfg_load(void);
void cfg_save(void);
void cfg_factory(void);		/* everything as new after a restart */
void cfg_set_volume(int v);
void cfg_lux(int raw, int ref);	/* 0, 0 = none */
void cfg_set_confirmed(int v);
void cfg_set_zb_dbm(int v);
void cfg_set_zb_on(int v);
void cfg_wake(void);		/* stores the alarm clock */
void cfg_wake_from(uint32_t t);
int cfg_set_api_key(const uint8_t *key);
#define LUX_TOP 5175		/* raw value, most the sensor can tell */
#define LUX_LOW 250		/* between these it can be compared with */
#define LUX_HIGH 4000		/* a lux meter */
#define LUX_REF 100000		/* sunshine */
#define cfg_int(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))

/* ---- clock.c ---- */
struct clock {
	int year, month, day, wday, hour, min, sec;	/* wday 0 = Sunday */
};
void clock_init(void);
void clock_set(uint32_t now, const char *tz);
uint32_t clock_now(void);	/* seconds since 1970, 0 = not known */
int clock_local(uint32_t t, struct clock *c);
uint32_t clock_next(uint32_t t, int minute);
int clock_zone(const char *tz);	/* -1 = damaged */
void clock_step(void);
void clock_server(void);	/* another one has been set */
#define CLOCK_ZONE "CET-1CEST,M3.5.0,M10.5.0/3"
#define CLOCK_SERVER "pool.ntp.org"
void netz_time(const char *server);	/* mw320/src/netz.c, calls clock_set() */

/* ---- wake.c: the alarm clock ---- */
enum { WAKE_REST, WAKE_LIGHT_UP, WAKE_RING, WAKE_SNOOZING };
#define WAKE_LIGHT 60		/* most minutes */
#define WAKE_SNOOZE 30
void wake_init(void);
void wake_step(uint32_t now);	/* once per second */
void wake_changed(void);	/* after new settings in cfg */
int wake_set(const char *key, const char *value);	/* or one as text, or a button */
void wake_try(int on);		/* rings now, or ends */
int wake_button(void);		/* 1 = the press was for the alarm clock */
int wake_state(void);
uint32_t wake_next(void);	/* time of the next alarm, 0 = none */
const char *wake_set_name(int i);	/* the choices of days, NULL = no more */
const char *wake_days(void);	/* the one that is set */
int wake_tone(void);	/* number as from siren_find() */

/* ---- english.c: the texts of the gateway for Home Assistant ---- */
const char *english(const char *de, char *o, int ol);	/* gives back o */
int english_is(const char *s, const char *de);	/* de itself or its English text */

/* ---- sign.c ---- */
#define SIGN_TRAILER 72		/* bytes behind the firmware */
#define SIGN_OK 1
#define SIGN_NONE 0
#define SIGN_WRONG -1
const char *sign_text(int rc);	/* for people */
int sign_check(uint32_t len, int (*read)(uint8_t *b, uint32_t n, uint32_t at),
	       const uint8_t *key);

/* ---- util.c ---- */
extern char dev_id[8];		/* last 3 MAC bytes, hex */
extern char dev_ip[16];
uint32_t crc32_mrvl(const void *data, uint32_t len, uint32_t crc);
int json_get_str(const char *js, const char *key, char *out, int outlen);
int json_get_int(const char *js, const char *key, int *out);
const char *json_get_obj(const char *js, const char *key);
int form_get(const char *body, const char *key, char *out, int outlen);
int text_ok(const char *s);	/* can be shown and sent to Home Assistant */
void reboot_later(int ms);
extern volatile int rebooting;
extern volatile int reboot_hold;	/* 1 = a restart has to wait */
int ver_newer(const char *a, const char *b);	/* "0.10.1" than "0.9.0" */

/* ---- alive.c ---- */
enum { ALIVE_API, ALIVE_WEB, ALIVE_LED, ALIVE_SENSOR, ALIVE_N };
void alive(int who);		/* "I still run" */
void alive_feed(void);		/* the watchdog waits longer */
void alive_wlan(int up);
void alive_start(void);
int alive_stuck(uint32_t now);
uint32_t uptime_s(void);
int heap_min(void);		/* the least free memory so far */
int wlan_rssi(void);		/* dBm, 0 = not known */
int net_send(int fd, const void *b, int n, int ms_max);
void wlan_check_ip(void);	/* main.c */

/* ---- name.c: the host name and the name for people ---- */
int host_ok(const char *s);
const char *host_default(void);	/* DGNWG02LM-XXXX */
const char *host_name(void);	/* the one in use */
const char *dev_name(void);	/* in Home Assistant and on the web page */
void host_step(void);

/* ---- setup.c: the setup WLAN ---- */
enum { SETUP_NO, SETUP_STAY, SETUP_SHORT };
int setup_state(void);		/* call once at the start */
void setup_open(void);		/* for some minutes, from the next start on */
void setup_done(void);		/* new WLAN is set, or back to the old one */
void setup_used(void);		/* somebody is on the setup page */
void setup_start(int ends);	/* captive portal; ends = 1: for some minutes */

/* ---- rng.c ---- */
void rnd_init(void);
void rnd_bytes(void *out, int n);
void rnd_add(uint32_t v);	/* anything unpredictable */

/* ---- led.c ---- */
void led_init(void);
void led_restore(void);	/* light state from the last run */
void led_set_rgb(uint8_t r, uint8_t g, uint8_t b);
/* state as seen by Home Assistant */
/* rainbow = 1: the color runs through the rainbow, r, g, b are kept */
struct led_state { int on; int bri; int r, g, b; int fx; int rainbow; };
extern struct led_state led_state;
/* Effects: how the ring shines, independent of color and sound */
struct led_effect { const char *key, *name; };	/* web, Home Assistant */
extern const struct led_effect led_effects[];
int led_effect_find(const char *s);	/* key or name, -1 = unknown */
void led_effect_set(const char *s);	/* the same for led_state, or the rainbow */
const char *led_effect_name(void);	/* the one of led_state */
int led_effect_level(int fx, uint32_t ms);	/* 0..255 */
void led_rainbow(uint32_t ms, uint8_t rgb[3]);
#define LED_RAINBOW_NAME "Regenbogen"	/* effect in Home Assistant */
void led_apply(void);	/* takes over led_state, the effect starts again */
/* light for some seconds, then as before; -1 = color or effect unknown */
int led_signal(const char *color, const char *fx, int seconds, int bri);
void led_warn(int on);		/* red flash over everything else */
void led_pause(int on);		/* dark for a look at the sensor */
void led_wake(int level);	/* sunrise, 0 = none, 255 = full */
int led_lit(void);
void led_status(int mode);	/* 0 off/user, 1 boot, 2 setup, 3 error,
				 * 4 button held, 5 let it go, 6 short setup,
				 * 7 initial version connected */

/* ---- audio.c ---- */
void audio_init(void);
/* tone: key or name of a built-in tone or name of an own one.
 * seconds: > 0, 0 = as long as usual for this tone, TONE_ONCE = once */
#define TONE_ONCE (-1)
void siren_start(const char *tone, int seconds, int volume);
void siren_wake(const char *tone, int seconds, int volume);	/* gets louder */
void siren_stop(void);
int siren_active(void);
void audio_stream(int announce);	/* plays what stream.c has loaded */
int audio_rate(void);
int audio_result(void);		/* 0 nothing played yet, 1 ok, -1 error */
int audio_diag(char *o, int ol);
struct tone { const char *key, *name; };	/* Home Assistant, web page */
#define TONES 14
extern const struct tone siren_tones[TONES];
int siren_find(const char *s);	/* built-in 0.., own TONES + slot, -1 = none */
const char *siren_name(int no, char *o, int ol);	/* in Home Assistant */

/* ---- speaker.c: mono sound of 22050 Hz, n = a multiple of 64 ---- */
void speaker_reset(void);
void speaker_shape(int16_t *in, int n);

/* ---- sounds.c: own tones in the former music partition ---- */
#define SND_RATE 22050		/* mono, 16 bit little endian */
#define SND_SLOTS 8
#define SND_NAME 24
#define SND_ROOM 0x1c0000	/* one place in the flash */
#define SND_DATA 0x1000		/* the samples start here, before is the header */
#define SND_MAGIC 0x31574744	/* "DGW1" */
struct snd_hdr {
	uint32_t magic, bytes, not_bytes, crc;
	char name[SND_NAME];
};
struct own_tone {
	char name[SND_NAME];
	uint32_t samples;	/* 0 = free */
};
extern struct own_tone own_tones[SND_SLOTS];
void snd_init(void);
void snd_quiet(void);		/* nothing reads the own tones any more */
int snd_slots(void);		/* so many places there are */
int snd_max_samples(void);	/* 0 = no room for own tones */
int snd_find(const char *name);
int snd_begin(uint32_t total, const char *name, char *msg, int msglen);
int snd_data(const uint8_t *data, uint32_t len, char *msg, int msglen);
int snd_end(char *msg, int msglen);
void snd_abort(void);
int snd_delete(int slot);
int snd_read(int slot, uint32_t pos, int16_t *out, int n);

/* ---- sensor.c ---- */
void sensor_start(void);
void button_init(void);
int button_level(void);
int read_lux(void);		/* now, raw, -1 = no sensor */
int lux_gain(int gain);		/* these two only in the thread of the sensor */
int lux_sample(void);
int lux_cal(int raw);

/* ---- luxtest.c, only in 0.8.x ---- */
int luxtest_wanted(void);
void luxtest_run(void);
int luxtest_json(char *out, int size);

/* rescue.c */
void crash_init(void);
int crash_diag(char *out, int outlen);
/* The last lines of the output (mw320/src/log.c).
 * They survive a restart and a change of the bank, so the other firmware can
 * show why it came back. pos counts to 2 * LOG_SIZE, then again from LOG_SIZE. */
#define LOG_MAGIC 0x21474f4c	/* "LOG!" */
#define LOG_SIZE  2032
struct log_keep {
	uint32_t magic, pos, text[LOG_SIZE / 4];
};
#ifdef __arm__
#define LOG_KEEP ((volatile struct log_keep *)0x480c0800)
#else
extern struct log_keep log_keep_pc;
#define LOG_KEEP (&log_keep_pc)
#endif
int log_text(char *out, int outlen);
void crash_note(int why);	/* a restart by alive.c */
/* the reason of a restart on purpose, shown after it */
enum { WHY_NONE, WHY_BUTTON, WHY_CONFIG, WHY_UPDATE, WHY_BANK, WHY_SETUP,
	WHY_FALLBACK, WHY_NEW_WLAN, WHY_SETUP_END, WHY_FACTORY, WHY_N };
void restart_note(int why);
const char *start_reason(void);
void button_learn(int level, uint32_t now);
int button_idle(void);
int button_other_bank(void);
extern volatile int lux_value;	/* smoothed, in lux once it is calibrated */
extern volatile int lux_smooth;	/* the same raw */
extern volatile int lux_adc[2];
void button_event(const char *type);	/* in api.c */

/* ---- jn5169.c ---- */
void jn_hold(void);
void jn_init(void);
void jn_set_on(int on);		/* 0 = stays in reset, no radio at all */
int jn_flash_begin(uint32_t total, int erase_eeprom, char *msg, int msglen);
int jn_flash_data(const uint8_t *data, uint32_t len, char *msg, int msglen);
int jn_flash_end(char *msg, int msglen);
void jn_flash_abort(void);
int jn_info(char *out, int outlen);
int jn_diag(char *o, int ol);
int jn_restart(char *msg, int msglen);
int jn_pair(char *msg, int msglen);
const char *jn_net(int *channel);
/* the version of the router firmware and its network, found out by jn_net() */
const char *jn_version(void);		/* "" = not known */
const char *jn_version_text(void);	/* for people */
int jn_joined(int *channel);
/* minutes the coordinator has not answered, 0 = it does, -1 = not known */
int jn_quiet(void);
int jn_reviving(void);	/* 1 = it will restart the silent chip soon */
#define JN_DBM_MIN -32
#define JN_DBM_MAX 10
int jn_power(int *dbm);		/* transmit power, 0 = not known */
int jn_power_can(void);		/* 1 = this router firmware can change it */
void jn_power_set(int dbm);	/* stores it and tells the chip soon */
int jn_empty(void);
unsigned jn_changes(void);
void jn_poll(void);
#define JN_NEWEST "26.10.0.9"	/* the newest one, see zigbee/ */
#define ZB_FILE "LumiRouter-DGNWG02LM.bin"	/* its name in the releases */
extern volatile int jn_busy;

/* ---- layout.c ---- */
#define BANK_MAX 0x100000	/* the biggest firmware */
int layout_grow(char *msg, int msglen);
int layout_start(uint32_t bank);	/* the address of the bank that starts next */

/* ---- ota.c ---- */
int ota_begin(uint32_t total, char *msg, int msglen);
int ota_data(const uint8_t *data, uint32_t len, char *msg, int msglen);
int ota_end(char *msg, int msglen);
void ota_need(const uint8_t *public_key);	/* only with a signature */
void ota_abort(void);
int fw_switch_to_other(char *msg, int msglen);
void fw_bank_info(char *out, int outlen);

/* ---- stream.c: sound from the network ---- */
#define STREAM_URL 512
enum { STREAM_IDLE, STREAM_PLAY, STREAM_ANNOUNCE };
void stream_init(void);
void stream_play(const char *url, int announce, uint32_t peer);
void stream_stop(void);
enum { STREAM_LOOK = 1, STREAM_INSTALL, STREAM_WHERE };
void stream_update(const char *url, int what);
int stream_state(void);
const char *stream_last(void);	/* result of the last one as text */
int stream_diag(char *o, int ol);
int stream_read(int16_t *out, int n);	/* for audio.c */
void stream_closed(void);

/* ---- api.c: Home Assistant connects itself (ESPHome protocol) ---- */
void api_start(void);
int api_clients(void);
int api_encrypted(void);	/* 1 = all of these connections are */
void api_forget_key(void);	/* Home Assistant sets a new one */
/* both ways to Home Assistant */
void ha_state_changed(void);
void ha_tones_changed(void);	/* tells Home Assistant the new list */
void ha_name_changed(void);

/* ---- mdns.c: Home Assistant finds the gateway ---- */
void mdns_start(void);		/* again after every WLAN connection */
void mdns_changed(void);	/* tells the new state to everybody */

/* ---- mqtt.c ---- */
void mqtt_start(void);
int mqtt_connected(void);
void mqtt_publish_state(void);
void mqtt_tones_changed(void);
void mqtt_name_changed(void);
void mqtt_button(const char *type);
void mqtt_forget(void);		/* removes the device from Home Assistant */

/* ---- guard.c ---- */
enum { WARN_NONE, WARN_JAM, WARN_WLAN, WARN_HA };
void guard_step(uint32_t now);	/* once per second */
void guard_link(int up);
unsigned wlan_losses(void);
int warn_state(void);
int button_ends(void);		/* 1 = the press has ended a warning or sound */
void button_press(int n);
int night_active(void);
int night_percent(int percent);	/* 100 while it is not dark */

/* ---- update.c ---- */
void update_step(uint32_t now);
enum { UPD_GW, UPD_ZIGBEE, UPD_N };	/* what: this chip or the other one */
const char *update_url(int what);	/* "" = does not look for updates */
const char *update_repo(void);	/* on GitHub, "" = not in this firmware */
const char *update_notes(int what);	/* page of the new version or "" */
void update_check(int what);
void update_install(int what, int eeprom);
void update_changed(int what);
int update_available(int what);
const char *update_installed(int what);	/* "" = not known */
const char *update_latest(int what);
const char *update_result(int what);
int update_percent(int what);	/* -1 = is not being installed */
int update_busy(void);
int update_open(int install, int size);
int update_data(const uint8_t *d, int n);
void update_moved(const char *to);	/* GitHub sends the newest version there */
void update_close(int install, const char *why);

/* ---- web.c ---- */
void web_start(void);

#ifdef DGW_MINI		/* what the shared files use of the missing ones */
#define night_percent(p) 100
#define guard_step(now) ((void)(now))
#define luxtest_wanted() 0
#define luxtest_run() ((void)0)
#define button_ends() 0
#define button_event(type) ((void)(type))
#define button_press(n) ((void)(n))
#define rnd_add(v) ((void)(v))
#endif

#endif
