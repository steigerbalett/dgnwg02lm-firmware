/* Direct connection to Home Assistant, without a broker.
 *
 * Speaks the native API of ESPHome, so the gateway works with the ESPHome
 * integration of Home Assistant. Home Assistant finds it by mDNS (mdns.c) and
 * connects to port 6053.
 *
 * Plain frame: 0x00, varint length, varint type, protobuf message.
 * Encrypted frame: 0x01, length (2 bytes), then encrypted: type (2), length
 * (2), protobuf message. The numbers of the messages and fields are from
 * api.proto (aioesphomeapi, MIT license).
 *
 * Without a key the gateway accepts plain connections. Home Assistant then
 * makes up a key and sends it, new versions over a connection that is
 * encrypted with the key 0, which only serves this purpose. From then on
 * nothing works without this key, until it is deleted in the web page.
 *
 * One thread does all the sending. The other ones only set flags.
 */
#include <string.h>
#include <stdio.h>
#include <lwip/sockets.h>
#include "dgw.h"
#include "noise.h"

#define PORT 6053
#define CLIENTS 3
#define PING_MS 60000
#define DEAD_MS 150000
#define DIAG_MS 60000
#define TIME_MS 3600000		/* asks for the time again */

/* message types */
enum {
	M_HELLO = 1, M_HELLO_R, M_AUTH, M_AUTH_R, M_BYE, M_BYE_R, M_PING,
	M_PING_R, M_DEVICE, M_DEVICE_R, M_LIST,
	M_L_BINARY = 12, M_L_LIGHT = 15, M_L_SENSOR, M_L_SWITCH, M_L_TEXT, M_LIST_DONE, M_SUBSCRIBE,
	M_S_BINARY = 21, M_S_LIGHT = 24, M_S_SENSOR, M_S_SWITCH, M_S_TEXT,
	M_C_LIGHT = 32, M_C_SWITCH, M_TIME = 36, M_TIME_R,
	M_L_ACTION = 41, M_C_ACTION,
	M_L_NUMBER = 49, M_S_NUMBER, M_C_NUMBER,
	M_L_SELECT, M_S_SELECT, M_C_SELECT,
	M_L_BUTTON = 61, M_C_BUTTON, M_L_MEDIA, M_S_MEDIA, M_C_MEDIA,
	M_L_TIME = 103, M_S_TIME, M_C_TIME,
	M_L_EVENT = 107, M_S_EVENT,
	M_L_UPDATE = 116, M_S_UPDATE, M_C_UPDATE,
	M_SET_KEY = 124, M_SET_KEY_R
};

/* keys of the entities, any number but 0. Home Assistant finds an entity again
 * by its key and its German id: only the names were changed to English. */
enum { K_LIGHT = 1, K_MEDIA, K_TONE, K_SIREN, K_LUX, K_BUTTON, K_RESTART,
	K_ACTION, K_SIGNAL, K_RSSI, K_UPTIME, K_LOSSES, K_REASON, K_UPDATE,
	K_ZIGBEE, K_ZB_NET, K_ZB_CHANNEL, K_ZB_UPDATE,
	K_WAKE, K_WAKE_TIME, K_WAKE_DAYS, K_WAKE_TONE, K_WAKE_VOL,
	K_WAKE_LIGHT, K_WAKE_SNOOZE, K_RINGING, K_PLAY, K_LIGHT_SIGNAL,
	K_WAKE_LATER, K_WAKE_STOP, K_ZB_POWER, K_ZB_ON };

static struct client {
	int fd;			/* -1 = free */
	uint8_t hello, subscribed, closing;
	uint8_t mode;		/* see below */
	uint8_t only_key;	/* key 0: may do nothing but set a key */
	struct noise noise;
	uint32_t peer, since, last_rx, last_ping;
	uint32_t skip;		/* rest of a message that is too long */
	int len;
	uint8_t rx[1100];
} cl[CLIENTS];

/* mode of a connection: not known yet, not encrypted, or the steps to an
 * encrypted one */
enum { NEW, PLAIN, WAIT_KEY, ENCRYPTED };

#define NAME 48			/* longest English name or state */

static volatile int dirty, relist;
static int cur_tone;		/* choice for the switch "Sirene" */
static char own_choice[SND_NAME];	/* its name, if it is an own tone */

/* button presses for Home Assistant */
static const char *ev[4];
static volatile unsigned ev_wr, ev_rd;

/* ---- protobuf: writing ---- */

static uint8_t tx[1600];
static int txn;
#define HEAD 8			/* room for the frame header */

static void w_byte(uint8_t b)
{
	if (txn < (int)sizeof(tx) - NOISE_TAG)
		tx[txn++] = b;
}

static void w_varint(uint32_t v)
{
	while (v > 0x7f) {
		w_byte(v | 0x80);
		v >>= 7;
	}
	w_byte(v);
}

static void w_int(int field, uint32_t v)
{
	w_varint(field << 3);
	w_varint(v);
}

static void w_fix(int field, uint32_t v)
{
	int i;

	w_varint(field << 3 | 5);
	for (i = 0; i < 4; i++)
		w_byte(v >> (8 * i));
}

static void w_float(int field, float f)
{
	uint32_t v;

	memcpy(&v, &f, 4);
	w_fix(field, v);
}

static void w_str(int field, const char *s)
{
	int n = strlen(s);

	w_varint(field << 3 | 2);
	w_varint(n);
	while (n--)
		w_byte(*s++);
}

static int varint_put(uint8_t *o, uint32_t v)
{
	int n = 0;

	while (v > 0x7f) {
		o[n++] = v | 0x80;
		v >>= 7;
	}
	o[n++] = v;
	return n;
}

static void drop(struct client *c)
{
	if (c->fd >= 0)
		lwip_close(c->fd);
	c->fd = -1;
}

static void begin(void)
{
	txn = HEAD;
}

/* A client that does not take the data is dropped, it must not block the
 * other ones. */
static void send_raw(struct client *c, const uint8_t *p, int left)
{
	if (c->fd >= 0 && net_send(c->fd, p, left, 2000) < 0) {
		wmprintf("[api] Verbindung haengt, getrennt\r\n");
		drop(c);
	}
}

/* sends the message in tx */
static void end(struct client *c, int type)
{
	uint8_t h[HEAD];
	uint8_t *p;
	int n = 1, len = txn - HEAD;

	if (c->fd < 0)
		return;
	if (c->mode == ENCRYPTED) {
		p = tx + HEAD - 4;
		p[0] = type >> 8;
		p[1] = type;
		p[2] = len >> 8;
		p[3] = len;
		len += 4;
		noise_encrypt(&c->noise, p, len);
		len += NOISE_TAG;
		p -= 3;
		p[0] = 1;
		p[1] = len >> 8;
		p[2] = len;
		send_raw(c, p, len + 3);
		return;
	}
	h[0] = 0;
	n += varint_put(h + n, len);
	n += varint_put(h + n, type);
	p = tx + HEAD - n;
	memcpy(p, h, n);
	send_raw(c, p, len + n);
}

/* ---- protobuf: reading ---- */

struct field {
	int no;
	uint32_t v;		/* number, or length of the bytes */
	const uint8_t *p;	/* bytes, */
	int n;			/* their length, 0 for a number */
};

static int r_varint(const uint8_t **p, const uint8_t *e, uint32_t *v)
{
	int sh;

	*v = 0;
	for (sh = 0; *p < e && sh < 70; sh += 7) {
		uint8_t b = *(*p)++;

		if (sh < 32)
			*v |= (uint32_t)(b & 0x7f) << sh;
		if (!(b & 0x80))
			return 0;
	}
	return -1;
}

/* next field of a message, 0 = end or damaged */
static int r_field(const uint8_t **p, const uint8_t *e, struct field *f)
{
	uint32_t t;
	int n;

	if (*p >= e || r_varint(p, e, &t) < 0)
		return 0;
	f->no = t >> 3;
	f->p = *p;
	f->n = 0;
	switch (t & 7) {
	case 0:
		return r_varint(p, e, &f->v) == 0;
	case 1:
	case 5:
		n = (t & 7) == 1 ? 8 : 4;
		if (e - *p < n)
			return 0;
		f->v = (*p)[0] | (*p)[1] << 8 | (*p)[2] << 16 |
		       (uint32_t)(*p)[3] << 24;
		*p += n;
		return 1;
	case 2:
		if (r_varint(p, e, &f->v) < 0 || f->v > (uint32_t)(e - *p))
			return 0;
		f->p = *p;
		f->n = f->v;
		*p += f->v;
		return 1;
	default:
		return 0;
	}
}

static float f_float(const struct field *f)
{
	float v;

	memcpy(&v, &f->v, 4);
	return v >= 0 && v <= 1 ? v : v > 1 ? 1 : 0;	/* all are 0..1 */
}

static void f_str(const struct field *f, char *o, int ol)
{
	int n = f->n < ol ? f->n : ol - 1;

	memcpy(o, f->p, n);
	o[n] = 0;
}

/* ---- what the gateway has ---- */

static void info(uint32_t key, const char *id, const char *name)
{
	begin();
	w_str(1, id);
	w_fix(2, key);
	w_str(3, name);
}

static void arg(const char *name, int type, const char *about, const char *def)
{
	uint8_t *len;
	int at;

	w_varint(3 << 3 | 2);
	at = txn;
	w_byte(0);		/* length, below 128 */
	w_str(1, name);
	w_int(2, type);
	w_str(3, about);
	if (def) {
		w_int(5, 1);
		w_str(6, def);
	}
	len = tx + at;
	*len = txn - at - 1;
}

/* a number for troubleshooting. Home Assistant adds it switched off, whoever
 * wants it turns it on there */
static void list_diag(struct client *c, uint32_t key, const char *id,
		      const char *name, const char *unit, const char *class,
		      const char *icon, int state_class)
{
	info(key, id, name);
	w_str(5, icon);
	w_str(6, unit);
	if (class)
		w_str(9, class);
	w_int(10, state_class);
	w_int(12, 1);		/* disabled by default */
	w_int(13, 2);		/* diagnostic */
	end(c, M_L_SENSOR);
}

/* the tones as a choice */
static void list_tones(struct client *c, uint32_t key, const char *id,
		       const char *name, int category)
{
	char b[NAME];
	int i;

	info(key, id, name);
	w_str(5, "mdi:music-note");
	for (i = 0; i < TONES + SND_SLOTS; i++)
		if (i < TONES || own_tones[i - TONES].samples)
			w_str(6, siren_name(i, b, sizeof(b)));
	w_int(8, category);
	end(c, M_L_SELECT);
}

static void list_number(struct client *c, uint32_t key, const char *id,
			const char *name, const char *icon, const char *unit,
			int min, int max)
{
	info(key, id, name);
	w_str(5, icon);
	w_float(6, min);
	w_float(7, max);
	w_float(8, 1);
	w_int(10, 1);		/* setting */
	w_str(11, unit);
	end(c, M_L_NUMBER);
}

/* the alarm clock */
static void list_button(struct client *c, uint32_t key, const char *id,
			const char *name, const char *icon)
{
	info(key, id, name);
	w_str(5, icon);
	end(c, M_L_BUTTON);
}

static void list_wake(struct client *c)
{
	const char *s;
	char b[NAME];
	int i;

	info(K_WAKE, "wecker", "Alarm clock");
	w_str(5, "mdi:alarm");
	end(c, M_L_SWITCH);
	info(K_WAKE_TIME, "weckzeit", "Alarm time");
	w_str(5, "mdi:clock-outline");
	end(c, M_L_TIME);
	info(K_WAKE_DAYS, "wecktage", "Alarm days");
	w_str(5, "mdi:calendar-week");
	for (i = 0; (s = wake_set_name(i)); i++)
		w_str(6, english(s, b, sizeof(b)));
	end(c, M_L_SELECT);
	info(K_RINGING, "wecker_klingelt", "Alarm ringing");
	w_str(8, "mdi:alarm-bell");
	end(c, M_L_BINARY);
	list_button(c, K_WAKE_LATER, "wecker_schlummern", "Snooze alarm",
		    "mdi:alarm-snooze");
	list_button(c, K_WAKE_STOP, "wecker_beenden", "Stop alarm",
		    "mdi:alarm-off");
	list_tones(c, K_WAKE_TONE, "weckton", "Alarm sound", 1);
	list_number(c, K_WAKE_VOL, "wecker_lautstaerke", "Alarm volume",
		    "mdi:volume-high", "%", 0, 100);
	list_number(c, K_WAKE_LIGHT, "wecklicht", "Wake-up light",
		    "mdi:weather-sunset-up", "min", 0, WAKE_LIGHT);
	list_number(c, K_WAKE_SNOOZE, "schlummern", "Snooze",
		    "mdi:alarm-snooze", "min", 0, WAKE_SNOOZE);
}

/* a tone with duration and volume, as siren.turn_on had */
static void list_play(struct client *c, uint32_t key, const char *id,
		      const char *tone, const char *seconds, const char *volume,
		      const char *about)
{
	begin();
	w_str(1, id);
	w_fix(2, key);
	arg(tone, 3, "Name of a sound in the list", NULL);
	arg(seconds, 1, "Seconds, 0 = as usual", "0");
	arg(volume, 1, "0 to 100, -1 = as set", "-1");
	w_str(5, about);
	end(c, M_L_ACTION);
}

static void list_signal(struct client *c, uint32_t key, const char *id,
			const char *color, const char *effect,
			const char *seconds, const char *bright, const char *about)
{
	begin();
	w_str(1, id);
	w_fix(2, key);
	arg(color, 3, "red, blue, rainbow, #ff8800, empty = end it", NULL);
	arg(effect, 3, "Name of a light effect, empty = Blink", "Blink");
	arg(seconds, 1, "Seconds", "10");
	arg(bright, 1, "0 to 100", "100");
	w_str(5, about);
	end(c, M_L_ACTION);
}

static void send_list(struct client *c)
{
	char b[NAME];
	int i;

	info(K_LIGHT, "licht", "Light");
	w_int(12, 35);		/* RGB with brightness */
	for (i = 0; led_effects[i].name; i++)
		w_str(11, english(led_effects[i].name, b, sizeof(b)));
	w_str(11, english(LED_RAINBOW_NAME, b, sizeof(b)));
	end(c, M_L_LIGHT);

	info(K_MEDIA, "lautsprecher", "Speaker");
	for (i = 0; i < 2; i++) {	/* 0 = media, 1 = announcements */
		int at;

		w_varint(9 << 3 | 2);
		at = txn;
		w_byte(0);
		w_str(1, "wav");
		w_int(2, SND_RATE);
		w_int(3, 1);
		w_int(4, i);
		w_int(5, 2);
		tx[at] = txn - at - 1;
	}
	/* play media, browse media, stop, volume, announcements */
	w_int(11, 1 << 9 | 1 << 17 | 1 << 12 | 1 << 2 | 1 << 20);
	end(c, M_L_MEDIA);

	list_tones(c, K_TONE, "ton", "Sound", 0);

	info(K_SIREN, "sirene", "Siren");
	w_str(5, "mdi:bullhorn");
	end(c, M_L_SWITCH);

	list_wake(c);

	info(K_LUX, "helligkeit", "Illuminance");
	w_str(6, "lx");
	w_str(9, "illuminance");
	w_int(10, 1);
	end(c, M_L_SENSOR);

	info(K_BUTTON, "taster", "Button");
	w_str(8, "button");
	w_str(9, "single");
	w_str(9, "double");
	w_str(9, "long");
	end(c, M_L_EVENT);

	info(K_RESTART, "neustart", "Restart");
	w_int(7, 1);		/* setting */
	w_str(8, "restart");
	end(c, M_L_BUTTON);

	list_play(c, K_PLAY, "play_sound", "sound", "duration", "volume",
		  "Plays a sound on the gateway");
	list_signal(c, K_LIGHT_SIGNAL, "light_signal", "color", "effect",
		    "duration", "brightness",
		    "Shows a light, then everything is as before");
	/* automations made before 0.9.3 */
	list_play(c, K_ACTION, "ton_abspielen", "ton", "dauer", "lautstaerke",
		  "Old name of play_sound");
	list_signal(c, K_SIGNAL, "licht_signal", "farbe", "effekt", "dauer",
		    "helligkeit", "Old name of light_signal");

	list_diag(c, K_RSSI, "wlan_signal", "Wi-Fi signal", "dBm",
		  "signal_strength", "mdi:wifi", 1);
	list_diag(c, K_UPTIME, "laufzeit", "Uptime", "s", "duration",
		  "mdi:timer-outline", 2);
	list_diag(c, K_LOSSES, "wlan_abbrueche", "Wi-Fi interruptions", "",
		  NULL, "mdi:wifi-alert", 2);
	info(K_REASON, "letzter_neustart", "Last restart");
	w_str(5, "mdi:restart-alert");
	w_int(6, 1);
	w_int(7, 2);
	end(c, M_L_TEXT);
	info(K_ZIGBEE, "zigbee_firmware", "Zigbee firmware");
	w_str(5, "mdi:zigbee");
	w_int(6, 1);
	w_int(7, 2);
	end(c, M_L_TEXT);
	info(K_ZB_NET, "zigbee_netz", "Zigbee network");
	w_str(5, "connectivity");
	w_int(7, 1);
	w_int(9, 2);
	end(c, M_L_BINARY);
	list_diag(c, K_ZB_CHANNEL, "zigbee_kanal", "Zigbee channel", "", NULL,
		  "mdi:zigbee", 0);
	list_number(c, K_ZB_POWER, "zigbee_sendeleistung",
		    "Zigbee transmit power", "mdi:antenna", "dBm", JN_DBM_MIN,
		    JN_DBM_MAX);
	info(K_ZB_ON, "zigbee_chip", "Zigbee chip");
	w_str(5, "mdi:zigbee");
	w_int(7, 1);		/* off by default */
	w_int(8, 1);		/* setting */
	end(c, M_L_SWITCH);

	for (i = 0; i < UPD_N; i++) {
		if (!update_url(i)[0])
			continue;
		if (i == UPD_GW)
			info(K_UPDATE, "firmware", "Firmware");
		else
			info(K_ZB_UPDATE, "zigbee_update", "Zigbee firmware");
		w_int(7, 1);	/* setting */
		w_str(8, "firmware");
		end(c, M_L_UPDATE);
	}

	begin();
	end(c, M_LIST_DONE);
}

/* number as from siren_find() */
static int chosen_tone(void)
{
	int i;

	if (own_choice[0]) {	/* may have been deleted or moved */
		i = snd_find(own_choice);
		if (i >= 0)
			return TONES + i;
		own_choice[0] = 0;
		cur_tone = 0;
	}
	return cur_tone;
}

static void send_lux(struct client *c)
{
	if (lux_value < 0)
		return;
	begin();
	w_fix(1, K_LUX);
	w_float(2, lux_value);
	end(c, M_S_SENSOR);
}

/* type M_S_SENSOR or M_S_NUMBER, both are built the same */
static void send_value(struct client *c, uint32_t key, float v, int missing,
		       int type)
{
	begin();
	w_fix(1, key);
	w_float(2, v);
	if (missing)
		w_int(3, 1);
	end(c, type);
}

static void send_number(struct client *c, uint32_t key, float v, int missing)
{
	send_value(c, key, v, missing, M_S_SENSOR);
}

static void send_text(struct client *c, uint32_t key, const char *s, int type)
{
	begin();
	w_fix(1, key);
	w_str(2, s);
	end(c, type);
}

static void send_bool(struct client *c, uint32_t key, int on, int type)
{
	begin();
	w_fix(1, key);
	w_int(2, on != 0);
	end(c, type);
}

static void send_diag(struct client *c)
{
	int rssi = wlan_rssi(), ch, net = jn_joined(&ch), dbm;
	char b[NAME];

	send_number(c, K_RSSI, rssi, !rssi);
	send_number(c, K_UPTIME, uptime_s(), 0);
	send_number(c, K_LOSSES, wlan_losses(), 0);
	send_text(c, K_REASON, english(start_reason(), b, sizeof(b)), M_S_TEXT);
	send_text(c, K_ZIGBEE, english(jn_version_text(), b, sizeof(b)),
		  M_S_TEXT);
	begin();
	w_fix(1, K_ZB_NET);
	w_int(2, net > 0 && jn_quiet() <= 0);
	if (net < 0)
		w_int(3, 1);
	end(c, M_S_BINARY);
	send_number(c, K_ZB_CHANNEL, ch, net <= 0);
	jn_power(&dbm);
	send_value(c, K_ZB_POWER, dbm, !jn_power_can(), M_S_NUMBER);
	send_bool(c, K_ZB_ON, cfg.zb_on, M_S_SWITCH);
}

static void send_update(struct client *c, int what)
{
	int p = update_percent(what);
	char b[200];

	if (!update_url(what)[0])
		return;
	begin();
	w_fix(1, what == UPD_GW ? K_UPDATE : K_ZB_UPDATE);
	if (!update_installed(what)[0])
		w_int(2, 1);	/* not known */
	if (p >= 0) {
		w_int(3, 1);
		w_int(4, 1);
		w_float(5, p);
	}
	w_str(6, update_installed(what));
	w_str(7, update_latest(what));
	w_str(8, what == UPD_GW ? "Gateway firmware" : "Zigbee firmware");
	w_str(9, english(update_result(what), b, sizeof(b)));
	w_str(10, update_notes(what));
	end(c, M_S_UPDATE);
}

static void send_wake(struct client *c)
{
	const struct { uint32_t key; int v; } num[] = {
		{ K_WAKE_VOL, cfg.wk_vol }, { K_WAKE_LIGHT, cfg.wk_light },
		{ K_WAKE_SNOOZE, cfg.wk_snooze } };
	char b[NAME];
	int i;

	send_bool(c, K_WAKE, cfg.wk_on, M_S_SWITCH);
	send_bool(c, K_RINGING, wake_state() == WAKE_RING, M_S_BINARY);
	begin();
	w_fix(1, K_WAKE_TIME);
	w_int(3, cfg.wk_time / 60);
	w_int(4, cfg.wk_time % 60);
	end(c, M_S_TIME);
	send_text(c, K_WAKE_DAYS, english(wake_days(), b, sizeof(b)), M_S_SELECT);
	send_text(c, K_WAKE_TONE, siren_name(wake_tone(), b, sizeof(b)),
		  M_S_SELECT);
	for (i = 0; i < 3; i++)
		send_value(c, num[i].key, num[i].v, 0, M_S_NUMBER);
}

static void send_states(struct client *c)
{
	int m = led_state.r;
	char b[NAME];

	if (led_state.g > m)
		m = led_state.g;
	if (led_state.b > m)
		m = led_state.b;
	begin();
	w_fix(1, K_LIGHT);
	w_int(2, led_state.on != 0);
	w_float(3, led_state.bri / 255.0f);
	w_int(11, 35);
	w_float(10, m / 255.0f);
	w_float(4, m ? (float)led_state.r / m : 0);
	w_float(5, m ? (float)led_state.g / m : 0);
	w_float(6, m ? (float)led_state.b / m : 0);
	w_str(9, english(led_effect_name(), b, sizeof(b)));
	end(c, M_S_LIGHT);

	begin();
	w_fix(1, K_MEDIA);
	/* idle or playing. Home Assistant does not know the state 4,
	 * "announcing", and would show nothing at all */
	w_int(2, stream_state() == STREAM_IDLE ? 1 : 2);
	w_float(3, cfg.volume / 100.0f);
	end(c, M_S_MEDIA);

	send_text(c, K_TONE, siren_name(chosen_tone(), b, sizeof(b)), M_S_SELECT);
	send_bool(c, K_SIREN, siren_active(), M_S_SWITCH);
	send_wake(c);
	send_update(c, UPD_GW);
	send_update(c, UPD_ZIGBEE);
}

/* ---- commands ---- */

static void cmd_light(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	float cb = 1, bri = 0, rgb[3] = { 0, 0, 0 };	/* 0 is left out */
	int on = led_state.on, has_bri = 0, has_rgb = 0, has_fx = 0;
	char fx[24] = "";

	while (r_field(&p, e, &f))
		switch (f.no) {
		case 1: if (f.v != K_LIGHT) return; break;
		case 2: if (f.v) on = 0; break;	/* 3 follows if it is on */
		case 3: on = f.v != 0; break;
		case 4: has_bri = f.v; break;
		case 5: bri = f_float(&f); break;
		case 6: has_rgb = f.v; break;
		case 7: case 8: case 9: rgb[f.no - 7] = f_float(&f); break;
		case 18: has_fx = f.v; break;
		case 19: f_str(&f, fx, sizeof(fx)); break;
		case 20: if (f.v) cb = 0; break;
		case 21: cb = f_float(&f); break;
		}
	if (has_bri)
		led_state.bri = (int)(bri * 255 + 0.5f);
	if (has_rgb) {
		led_state.rainbow = 0;
		led_state.r = (int)(rgb[0] * cb * 255 + 0.5f);
		led_state.g = (int)(rgb[1] * cb * 255 + 0.5f);
		led_state.b = (int)(rgb[2] * cb * 255 + 0.5f);
	}
	if (has_fx)
		led_effect_set(fx);
	led_state.on = on;
	if (on && led_state.bri == 0)
		led_state.bri = 255;
	led_apply();
}

static void cmd_media(struct client *c, const uint8_t *p, const uint8_t *e)
{
	static char url[STREAM_URL];
	struct field f;
	int has_cmd = 0, cmd = 0, announce = 0, has_vol = 0;
	float vol = 0;

	url[0] = 0;
	while (r_field(&p, e, &f))
		switch (f.no) {
		case 1: if (f.v != K_MEDIA) return; break;
		case 2: has_cmd = f.v; break;
		case 3: cmd = f.v; break;
		case 4: has_vol = f.v; break;
		case 5: vol = f_float(&f); break;
		case 7:
			if (f.v >= sizeof(url)) {
				wmprintf("[api] Adresse zu lang\r\n");
				return;
			}
			f_str(&f, url, sizeof(url));
			break;
		case 9: announce = f.v; break;
		}
	if (has_vol)
		cfg_set_volume((int)(vol * 100 + 0.5f));
	if (url[0])
		stream_play(url, announce, c->peer);
	else if (has_cmd && cmd == 2)
		stream_stop();
}

static void cmd_select(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	char name[SND_NAME] = "";
	uint32_t key = 0;
	int no;

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			key = f.v;
		if (f.no == 2)
			f_str(&f, name, sizeof(name));
	}
	if (key == K_WAKE_DAYS || key == K_WAKE_TONE)
		wake_set(key == K_WAKE_DAYS ? "days" : "tone", name);
	if (key != K_TONE)
		return;
	no = siren_find(name);
	if (no < 0)
		return;
	own_choice[0] = 0;
	if (no >= TONES)
		strcpy(own_choice, own_tones[no - TONES].name);
	else
		cur_tone = no;
}

static void cmd_switch(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	uint32_t key = 0;
	int on = 0, no = chosen_tone();

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			key = f.v;
		if (f.no == 2)
			on = f.v;
	}
	if (key == K_WAKE)
		wake_set("on", on ? "ON" : "OFF");
	if (key == K_ZB_ON)
		jn_set_on(on);
	if (key != K_SIREN)
		return;
	if (on)
		siren_start(no < TONES ? siren_tones[no].key :
			    own_tones[no - TONES].name, 0, -1);
	else if (siren_active())
		siren_stop();
}

/* time and most of the numbers are for the alarm clock */
static void cmd_number(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	uint32_t key = 0;
	float v = 0;
	char s[12];

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			key = f.v;
		if (f.no == 2)
			memcpy(&v, &f.v, 4);
	}
	if (key == K_ZB_POWER) {
		if (v >= JN_DBM_MIN && v <= JN_DBM_MAX)	/* not NaN */
			jn_power_set((int)(v + 100.5f) - 100);
		return;
	}
	snprintf(s, sizeof(s), "%d", v >= 0 && v <= 100 ? (int)(v + 0.5f) : 0);
	if (key == K_WAKE_VOL)
		wake_set("volume", s);
	else if (key == K_WAKE_LIGHT)
		wake_set("light", s);
	else if (key == K_WAKE_SNOOZE)
		wake_set("snooze", s);
}

static void cmd_clock(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	uint32_t v[3] = { 0, 0, 0 };	/* key, hour, minute */
	char s[24];

	while (r_field(&p, e, &f))
		if (f.no >= 1 && f.no <= 3)
			v[f.no - 1] = f.v;
	snprintf(s, sizeof(s), "%lu:%lu", (unsigned long)v[1],
		 (unsigned long)v[2]);
	if (v[0] == K_WAKE_TIME)
		wake_set("time", s);
}

static void cmd_button(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	uint32_t key = 0;

	while (r_field(&p, e, &f))
		if (f.no == 1)
			key = f.v;
	if (key == K_WAKE_LATER) {
		wake_set("snooze_now", "");
	} else if (key == K_WAKE_STOP) {
		wake_set("stop", "");
	} else if (key == K_RESTART) {
		restart_note(WHY_BUTTON);
		reboot_later(1000);
	}
}

static void cmd_action(const uint8_t *p, const uint8_t *e)
{
	struct field f, g;
	char s[2][SND_NAME] = { "", "" };
	int v[4] = { 0, 0, 0, 0 }, n = 0;
	uint32_t key = 0;

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			key = f.v;
		if (f.no == 2 && n < 4) {	/* in the order of the list */
			const uint8_t *q = f.p, *qe = f.p + f.n;

			while (r_field(&q, qe, &g)) {
				if (g.no == 4 && n < 2)
					f_str(&g, s[n], sizeof(s[n]));
				if (g.no == 5)	/* zigzag */
					v[n] = (int)(g.v >> 1) ^
					       -(int)(g.v & 1);
			}
			n++;	/* a number that is left out is 0 */
		}
	}
	if (key == K_SIGNAL || key == K_LIGHT_SIGNAL) {
		if (led_signal(s[0], s[1], v[2], n > 3 ? v[3] : -1) < 0)
			wmprintf("[api] Farbe \"%s\" oder Effekt \"%s\" "
				 "unbekannt\r\n", s[0], s[1]);
		return;
	}
	if (key != K_ACTION && key != K_PLAY)
		return;
	if (siren_find(s[0]) < 0) {
		wmprintf("[api] Ton \"%s\" unbekannt\r\n", s[0]);
		return;
	}
	siren_start(s[0], v[1] < 0 ? 0 : v[1], n > 2 ? v[2] : -1);
}

static void cmd_update(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	int cmd = 0, what = -1;

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			what = f.v == K_UPDATE ? UPD_GW :
			       f.v == K_ZB_UPDATE ? UPD_ZIGBEE : -1;
		if (f.no == 2)
			cmd = f.v;
	}
	if (what >= 0 && cmd == 1)
		update_install(what, 0);
	else if (what >= 0 && cmd == 2)
		update_check(what);
}

/* key as 44 characters base64, nothing = no encryption any more */
static int cmd_set_key(const uint8_t *p, const uint8_t *e)
{
	static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
				  "abcdefghijklmnopqrstuvwxyz0123456789+/";
	struct field f;
	uint8_t key[33], any = 0;
	char s[48] = "";
	uint32_t v = 0;
	const char *q;
	int i, n = 0;

	while (r_field(&p, e, &f))
		if (f.no == 1)
			f_str(&f, s, sizeof(s));
	if (!s[0])
		return cfg_set_api_key(NULL);
	if (strlen(s) != 44 || s[43] != '=')
		return -1;
	for (i = 0; i < 43; i++) {
		q = strchr(set, s[i]);
		if (!q)
			return -1;
		v = v << 6 | (q - set);
		if (i % 4 == 3 || i == 42) {
			if (i == 42)
				v <<= 6;
			key[n++] = v >> 16;
			key[n++] = v >> 8;
			if (n < 32)
				key[n++] = v;
		}
	}
	for (i = 0; i < 32; i++)
		any |= key[i];
	return any ? cfg_set_api_key(key) : -1;
}

/* Home Assistant answers with the time and its time zone */
static void ask_time(struct client *c)
{
	begin();
	end(c, M_TIME);
}

static void cmd_time(const uint8_t *p, const uint8_t *e)
{
	struct field f;
	char tz[CFG_STR] = "";
	uint32_t t = 0;

	while (r_field(&p, e, &f)) {
		if (f.no == 1)
			t = f.v;
		else if (f.no == 2 && f.n < CFG_STR)
			f_str(&f, tz, sizeof(tz));
	}
	clock_set(t, tz);
}

static void message(struct client *c, uint32_t type, const uint8_t *p, int n)
{
	const uint8_t *e = p + n;
	char b[64];
	uint8_t mac[6] = { 0 };

	switch (type) {
	case M_HELLO:
		c->hello = 1;
		begin();
		w_int(1, 1);
		w_int(2, 11);	/* version 1.11 */
		w_str(3, "DGNWG02LM " DGW_VERSION);
		snprintf(b, sizeof(b), "dgw-%s", dev_id);
		w_str(4, b);
		end(c, M_HELLO_R);
		return;
	case M_BYE:
		begin();
		end(c, M_BYE_R);
		drop(c);
		return;
	case M_BYE_R:
		drop(c);
		return;
	case M_PING:
		begin();
		end(c, M_PING_R);
		return;
	case M_AUTH:		/* older versions ask, there is no password */
		begin();
		end(c, M_AUTH_R);
		return;
	}
	if (!c->hello)
		return;
	switch (type) {
	case M_DEVICE:
		wlan_get_mac_address(mac);
		begin();
		snprintf(b, sizeof(b), "dgw-%s", dev_id);
		w_str(2, b);
		snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0],
			 mac[1], mac[2], mac[3], mac[4], mac[5]);
		w_str(3, b);
		w_str(4, DGW_VERSION);
		w_str(6, "DGNWG02LM");
		w_int(10, 80);	/* link to the web page */
		w_str(12, DGW_MAKER);
		w_str(13, dev_name());
		w_int(19, 1);	/* encryption possible */
		if (!cfg.api_key_set)
			w_int(26, 1);	/* key can be set with the key 0 */
		end(c, M_DEVICE_R);
		return;
	case M_SET_KEY:
		n = cmd_set_key(p, e);
		begin();
		if (n == 0)
			w_int(1, 1);
		end(c, M_SET_KEY_R);
		if (n == 0) {
			wmprintf("[api] Verschluesselung %s\r\n",
				 cfg.api_key_set ? "eingerichtet" : "aus");
			relist = 1;	/* all connect again */
			mdns_changed();
		}
		return;
	}
	if (c->only_key)
		return;
	switch (type) {
	case M_LIST:
		send_list(c);
		return;
	case M_SUBSCRIBE:
		c->subscribed = 1;
		send_states(c);
		send_lux(c);
		send_diag(c);
		ask_time(c);
		return;
	case M_TIME_R:
		cmd_time(p, e);
		return;
	case M_C_LIGHT:
		cmd_light(p, e);
		break;
	case M_C_SWITCH:
		cmd_switch(p, e);
		break;
	case M_C_NUMBER:
		cmd_number(p, e);
		break;
	case M_C_TIME:
		cmd_clock(p, e);
		break;
	case M_C_SELECT:
		cmd_select(p, e);
		break;
	case M_C_MEDIA:
		cmd_media(c, p, e);
		break;
	case M_C_ACTION:
		cmd_action(p, e);
		break;
	case M_C_UPDATE:
		cmd_update(p, e);
		break;
	case M_C_BUTTON:
		cmd_button(p, e);
		break;
	default:		/* logs and so on: nothing to do */
		return;
	}
	dirty = 1;
}

/* ---- encryption ---- */

/* unencrypted frame of the handshake */
static void raw_frame(struct client *c, int status, const void *d, int len)
{
	uint8_t b[80];

	b[0] = 1;
	b[1] = 0;
	b[2] = len + 1;
	b[3] = status;
	memcpy(b + 4, d, len);
	send_raw(c, b, len + 4);
}

static void refuse(struct client *c, const char *why)
{
	raw_frame(c, 1, why, strlen(why));
	drop(c);
}

/* one frame of a client that wants encryption */
static void noise_frame(struct client *c, uint8_t *p, int len)
{
	static const uint8_t zero[NOISE_KEY];
	uint8_t b[NOISE_MSG], mac[6] = { 0 };
	char s[32];
	int n;

	switch (c->mode) {
	case NEW:
		noise_start(&c->noise, p, len);
		wlan_get_mac_address(mac);
		n = snprintf(s, sizeof(s), "dgw-%s", dev_id) + 1;
		snprintf(s + n, sizeof(s) - n, "%02x%02x%02x%02x%02x%02x",
			 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
		raw_frame(c, 1, s, n + 13);	/* 1 = the only protocol */
		c->mode = WAIT_KEY;
		return;
	case WAIT_KEY:
		if (len != NOISE_MSG + 1 || p[0] != 0) {
			refuse(c, "Bad handshake packet len");
			return;
		}
		if (noise_answer(&c->noise, cfg.api_key_set ? cfg.api_key :
				 zero, p + 1, b) == 0) {
			c->only_key = !cfg.api_key_set;
			raw_frame(c, 0, b, NOISE_MSG);
			c->mode = ENCRYPTED;
		} else if (cfg.api_key_set) {
			refuse(c, "Handshake MAC failure");
		} else {
			/* the key was deleted here: this answer tells that
			 * there is no encryption, Home Assistant then asks
			 * its user */
			send_raw(c, (const uint8_t *)"\0\0\0", 3);
			drop(c);
		}
		return;
	case ENCRYPTED:
		n = noise_decrypt(&c->noise, p, len);
		if (n < 4) {
			drop(c);
			return;
		}
		message(c, p[0] << 8 | p[1], p + 4, n - 4);
		return;
	}
}

/* ---- connections ---- */

static void receive(struct client *c)
{
	int n = lwip_recv(c->fd, c->rx + c->len, sizeof(c->rx) - c->len,
			  MSG_DONTWAIT);
	int fd = c->fd;

	if (n <= 0) {
		drop(c);
		return;
	}
	c->last_rx = os_ticks_to_msec(os_ticks_get());
	rnd_add(c->last_rx);
	c->len += n;
	while (c->len > 0 && c->fd == fd) {
		const uint8_t *p = c->rx + 1, *e = c->rx + c->len;
		uint32_t len, type;
		int used;

		if (c->skip) {
			used = c->skip < (uint32_t)c->len ? (int)c->skip :
							    c->len;
			c->skip -= used;
		} else if (c->rx[0] == 1 && c->mode != PLAIN) {
			if (c->len < 3)
				return;
			len = c->rx[1] << 8 | c->rx[2];
			used = 3 + len;
			if (used > (int)sizeof(c->rx)) {
				if (c->mode != ENCRYPTED) {
					drop(c);
					return;
				}
				c->skip = used;	/* counts as received */
				c->noise.nrx++;
				used = 0;
			} else if (used > c->len) {
				return;
			} else {
				noise_frame(c, c->rx + 3, len);
			}
		} else {
			if (c->rx[0] != 0 || c->mode > PLAIN) {
				drop(c);
				return;
			}
			if (c->mode == NEW && cfg.api_key_set) {
				refuse(c, "Bad indicator byte");
				return;
			}
			c->mode = PLAIN;
			if (r_varint(&p, e, &len) < 0 ||
			    r_varint(&p, e, &type) < 0) {
				if (c->len > 12)
					drop(c);
				return;	/* not complete yet */
			}
			used = p - c->rx;
			if (len > sizeof(c->rx) - 12) {
				c->skip = len;
			} else if (len > (uint32_t)(e - p)) {
				return;
			} else {
				message(c, type, p, len);
				used += len;
			}
		}
		c->len -= used;
		memmove(c->rx, c->rx + used, c->len);
	}
}

static void accept_client(int ls, uint32_t now)
{
	struct sockaddr_in sa;
	socklen_t sl = sizeof(sa);
	int fd = lwip_accept(ls, (struct sockaddr *)&sa, &sl), i, k = 0;
	int sub, sub_k;

	if (fd < 0)
		return;
	for (i = 0; i < CLIENTS; i++) {
		if (cl[i].fd < 0) {
			k = i;
			break;
		}
		/* The one that was silent the longest, but Home Assistant only
		 * when nobody else is there: anybody can open a connection. */
		sub = cl[i].subscribed && !cl[i].closing;
		sub_k = cl[k].subscribed && !cl[k].closing;
		if (sub != sub_k ? sub_k :
		    now - cl[i].last_rx > now - cl[k].last_rx)
			k = i;
	}
	drop(&cl[k]);
	memset(&cl[k], 0, sizeof(cl[k]));
	cl[k].fd = fd;
	cl[k].peer = sa.sin_addr.s_addr;
	cl[k].last_rx = cl[k].last_ping = now;
}

static void goodbye(struct client *c, uint32_t now)
{
	begin();
	end(c, M_BYE);
	c->closing = 1;
	c->since = now;
}

static void step(int ls)
{
	static uint32_t lux_ms, diag_ms, time_ms;
	static int lux_sent = -1;
	static unsigned zigbee;
	struct timeval tv = { 0, 100000 };
	fd_set rs;
	int i, max = ls, r, d, bye, lux = 0, diag;
	const char *press = NULL;
	int clock = 0;
	uint32_t now;

	alive(ALIVE_API);
	FD_ZERO(&rs);
	FD_SET(ls, &rs);
	for (i = 0; i < CLIENTS; i++)
		if (cl[i].fd >= 0) {
			FD_SET(cl[i].fd, &rs);
			if (cl[i].fd > max)
				max = cl[i].fd;
		}
	r = lwip_select(max + 1, &rs, NULL, NULL, &tv);
	if (r < 0) {
		os_thread_sleep(os_msec_to_ticks(100));
		return;
	}
	if (r > 0) {
		for (i = 0; i < CLIENTS; i++)
			if (cl[i].fd >= 0 && FD_ISSET(cl[i].fd, &rs))
				receive(&cl[i]);
		if (FD_ISSET(ls, &rs))
			accept_client(ls, os_ticks_to_msec(os_ticks_get()));
	}
	/* only now: an older time than last_rx would look like a very long
	 * silence below */
	now = os_ticks_to_msec(os_ticks_get());

	d = dirty;
	dirty = 0;
	diag = now - diag_ms > DIAG_MS || zigbee != jn_changes();
	if (diag) {
		diag_ms = now;
		if (zigbee != jn_changes())
			d = 1;	/* it is in the update as well */
		zigbee = jn_changes();
	}
	if (now - time_ms > TIME_MS) {
		time_ms = now;
		clock = 1;
	}
	bye = relist || rebooting;
	relist = 0;
	if (ev_rd != ev_wr)
		press = ev[ev_rd++ % 4];
	if (lux_value >= 0 && lux_value != lux_sent) {
		int diff = lux_value - lux_sent;

		diff = diff < 0 ? -diff : diff;
		lux = now - lux_ms > 60000 ||
		      (now - lux_ms > 5000 && diff > 1 + lux_sent / 10);
		if (lux) {
			lux_sent = lux_value;
			lux_ms = now;
		}
	}
	for (i = 0; i < CLIENTS; i++) {
		struct client *c = &cl[i];

		if (c->fd < 0)
			continue;
		if (c->closing) {
			if (now - c->since > 2000)
				drop(c);
			continue;
		}
		if (c->subscribed && press) {
			begin();
			w_fix(1, K_BUTTON);
			w_str(2, press);
			end(c, M_S_EVENT);
		}
		if (c->subscribed && d)
			send_states(c);
		if (c->subscribed && lux)
			send_lux(c);
		if (c->subscribed && diag)
			send_diag(c);
		if (c->subscribed && clock)
			ask_time(c);
		if (bye) {
			/* Home Assistant comes back after some seconds and
			 * reads the list of the tones again */
			goodbye(c, now);
			continue;
		}
		if (now - c->last_rx > DEAD_MS) {
			drop(c);
		} else if (now - c->last_rx > PING_MS &&
			   now - c->last_ping > PING_MS / 2) {
			c->last_ping = now;
			begin();
			end(c, M_PING);
		}
	}
}

static int listen_on(int port)
{
	struct sockaddr_in sa;
	int ls = lwip_socket(AF_INET, SOCK_STREAM, 0), one = 1;

	if (ls < 0)
		return -1;
	lwip_setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);
	sa.sin_addr.s_addr = htonl(INADDR_ANY);
	if (lwip_bind(ls, (struct sockaddr *)&sa, sizeof(sa)) < 0 ||
	    lwip_listen(ls, 3) < 0) {
		lwip_close(ls);
		return -1;
	}
	return ls;
}

static void api_main(os_thread_arg_t a)
{
	int ls, i;

	for (i = 0; i < CLIENTS; i++)
		cl[i].fd = -1;
	rnd_init();
	while ((ls = listen_on(PORT)) < 0)
		os_thread_sleep(os_msec_to_ticks(2000));
	wmprintf("[api] wartet auf Home Assistant, Port %d\r\n", PORT);
	while (1)
		step(ls);
}

static int running;

void api_start(void)
{
	static os_thread_t thread;
	static os_thread_stack_define(stack, 6144);

	if (running)
		return;
	running = 1;
	os_thread_create(&thread, "api", api_main, NULL, &stack, OS_PRIO_2);
}

/* number of clients that follow the states, usually one */
int api_clients(void)
{
	int i, n = 0;

	for (i = 0; running && i < CLIENTS; i++)
		n += cl[i].fd >= 0 && cl[i].subscribed;
	return n;
}

int api_encrypted(void)
{
	int i, n = 0;

	for (i = 0; running && i < CLIENTS; i++) {
		if (cl[i].fd < 0 || !cl[i].subscribed)
			continue;
		if (cl[i].mode != ENCRYPTED)
			return 0;
		n++;
	}
	return n > 0;
}

void api_forget_key(void)
{
	if (!cfg.api_key_set || cfg_set_api_key(NULL) < 0)
		return;
	wmprintf("[api] Schluessel geloescht\r\n");
	relist = 1;
	mdns_changed();
}

/* ---- both ways to Home Assistant ---- */

void ha_state_changed(void)
{
	dirty = 1;
	mqtt_publish_state();
}

/* also for an entity that comes or goes */
void ha_tones_changed(void)
{
	relist = 1;
	mqtt_tones_changed();
}

/* Home Assistant reads the name while it connects */
void ha_name_changed(void)
{
	relist = 1;
	mdns_changed();
	mqtt_name_changed();
}

void button_event(const char *type)
{
	wmprintf("[dgw] Taster: %s\r\n", type);
	if (ev_wr - ev_rd < 4)
		ev[ev_wr++ % 4] = type;
	mqtt_button(type);
}
