/* MQTT client with Home Assistant discovery.
 * Topics: dgw/<id>/...   Discovery: homeassistant/<component>/dgw_<id>/...
 * Packet encoding by Eclipse Paho MQTTPacket (from the SDK).
 */
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <MQTTPacket.h>
#include "dgw.h"

static int sock = -1;
static volatile int connected;
static os_mutex_t tx_mutex;
static os_mutex_t pub_mutex;	/* shared topic[]/pl[] buffers */
#define PUB_LOCK() os_mutex_get(&pub_mutex, OS_WAIT_FOREVER)
#define PUB_UNLOCK() os_mutex_put(&pub_mutex)
static unsigned char txbuf[1400];
static unsigned char rxbuf[1024];
static char topic[96], pl[1200];
static unsigned short pkt_id = 1;

int mqtt_connected(void)
{
	return connected;
}

static int sock_write(const unsigned char *b, int n)
{
	return net_send(sock, b, n, 10000);
}

static int sock_getfn(unsigned char *b, int n)
{
	int got = 0, r;

	while (got < n) {
		fd_set rs;
		struct timeval tv = { 10, 0 };

		FD_ZERO(&rs);
		FD_SET(sock, &rs);
		if (lwip_select(sock + 1, &rs, NULL, NULL, &tv) <= 0)
			return -1;
		/* Other threads send on this connection. While one of them waits
		 * for lwIP, nobody else may: both would wait for the same
		 * semaphore, and the wrong one would go on. */
		os_mutex_get(&tx_mutex, OS_WAIT_FOREVER);
		r = lwip_recv(sock, b + got, n - got, MSG_DONTWAIT);
		os_mutex_put(&tx_mutex);
		if (r <= 0)
			return -1;
		got += r;
	}
	return got;
}

static int publish(const char *t, const char *payload, int retain)
{
	MQTTString ts = MQTTString_initializer;
	int len, ret = -1;

	os_mutex_get(&tx_mutex, OS_WAIT_FOREVER);
	if (sock < 0) {
		os_mutex_put(&tx_mutex);
		return -1;
	}
	ts.cstring = (char *)t;
	len = MQTTSerialize_publish(txbuf, sizeof(txbuf), 0, 0, retain, 0, ts,
				    (unsigned char *)payload, strlen(payload));
	if (len > 0)
		ret = sock_write(txbuf, len);
	os_mutex_put(&tx_mutex);
	return ret;
}

static int pub_fmt(const char *t, int retain, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(pl, sizeof(pl), fmt, ap);
	va_end(ap);
	return publish(t, pl, retain);
}

#define T(...) (snprintf(topic, sizeof(topic), __VA_ARGS__), topic)

static void dev_block(char *out, int len)
{
	snprintf(out, len,
		 "\"avty_t\":\"dgw/%s/status\",\"dev\":{\"ids\":[\"dgw_%s\"],"
		 "\"name\":\"%s\",\"mf\":\"" DGW_MAKER "\","
		 "\"mdl\":\"DGNWG02LM\",\"sw\":\"" DGW_VERSION "\","
		 "\"cu\":\"http://%s/\"}",
		 dev_id, dev_id, dev_name(), dev_ip);
}

#define NAME 48			/* longest English name or state */

static char list[600];		/* choices of an entity, with PUB_LOCK held */

static int choice(int n, const char *s)
{
	n += snprintf(list + n, sizeof(list) - n, "%s\"%s\"", n ? "," : "", s);
	return n < (int)sizeof(list) ? n : (int)sizeof(list) - 1;
}

/* The alarm clock, called with PUB_LOCK held. All of it is in one state, and
 * every setting and button has a topic of its own. */
static const struct { const char *type, *key, *name, *more; } wake[] = {
	{ "switch", "on", "Alarm clock", "\"ic\":\"mdi:alarm\"," },
	{ "time", "time", "Alarm time", "\"ic\":\"mdi:clock-outline\"," },
	{ "select", "days", "Alarm days", "\"ic\":\"mdi:calendar-week\"," },
	{ "binary_sensor", "ringing", "Alarm ringing",
	  "\"ic\":\"mdi:alarm-bell\"," },
	{ "button", "snooze_now", "Snooze alarm",
	  "\"ic\":\"mdi:alarm-snooze\"," },
	{ "button", "stop", "Stop alarm", "\"ic\":\"mdi:alarm-off\"," },
	{ "select", "tone", "Alarm sound", "\"ic\":\"mdi:music-note\","
	  "\"ent_cat\":\"config\"," },
	{ "number", "volume", "Alarm volume",
	  "\"ic\":\"mdi:volume-high\",\"ent_cat\":\"config\",\"min\":0,"
	  "\"max\":100,\"unit_of_meas\":\"%\"," },
	{ "number", "light", "Wake-up light",
	  "\"ic\":\"mdi:weather-sunset-up\",\"ent_cat\":\"config\","
	  "\"min\":0,\"max\":60,\"unit_of_meas\":\"min\"," },
	{ "number", "snooze", "Snooze", "\"ic\":\"mdi:alarm-snooze\","
	  "\"ent_cat\":\"config\",\"min\":0,\"max\":30,"
	  "\"unit_of_meas\":\"min\"," },
};
#define WAKE_N ((int)(sizeof(wake) / sizeof(wake[0])))

static const char *wake_topic(int i)
{
	return T("homeassistant/%s/dgw_%s/wake_%s/config", wake[i].type, dev_id,
		 wake[i].key);
}

static void publish_wake(const char *dev)
{
	char cmd[60], state[80], b[NAME];
	int i, j, n;

	for (i = 0; i < WAKE_N; i++) {
		n = 0;
		list[0] = cmd[0] = state[0] = 0;
		for (j = 0; !strcmp(wake[i].key, "days") && wake_set_name(j); j++)
			n = choice(n, english(wake_set_name(j), b, sizeof(b)));
		for (j = 0; !strcmp(wake[i].key, "tone") && j < TONES + SND_SLOTS; j++)
			if (j < TONES || own_tones[j - TONES].samples)
				n = choice(n, siren_name(j, b, sizeof(b)));
		if (strcmp(wake[i].key, "ringing"))
			snprintf(cmd, sizeof(cmd), "\"cmd_t\":\"dgw/%s/wake/%s\",",
				 dev_id, wake[i].key);
		if (strcmp(wake[i].type, "button"))
			snprintf(state, sizeof(state), "\"stat_t\":\"dgw/%s/wake\","
				 "\"val_tpl\":\"{{value_json.%s}}\",", dev_id,
				 wake[i].key);
		pub_fmt(wake_topic(i), 1, "{\"name\":\"%s\","
			"\"uniq_id\":\"dgw_%s_wake_%s\",%s%s%s%s%s%s%s}",
			wake[i].name, dev_id, wake[i].key, wake[i].more, cmd,
			n ? "\"options\":[" : "", list, n ? "]," : "", state,
			dev);
	}
}

/* the siren with its tones, called with PUB_LOCK held */
static void publish_siren(const char *dev)
{
	int i, n = 0;

	for (i = 0; i < TONES; i++)
		n = choice(n, siren_tones[i].key);
	for (i = 0; i < SND_SLOTS; i++)
		if (own_tones[i].samples)
			n = choice(n, own_tones[i].name);
	pub_fmt(T("homeassistant/siren/dgw_%s/siren/config", dev_id), 1,
		"{\"name\":\"Siren\",\"uniq_id\":\"dgw_%s_siren\","
		"\"cmd_t\":\"dgw/%s/siren/set\",\"stat_t\":\"dgw/%s/siren/state\","
		"\"available_tones\":[%s],\"support_duration\":true,"
		"\"support_volume_set\":true,%s}",
		dev_id, dev_id, dev_id, list, dev);
}

/* switched off in Home Assistant until somebody wants them */
static const struct { const char *key, *name, *more; } diag[] = {
	{ "rssi", "Wi-Fi signal", "\"dev_cla\":\"signal_strength\","
	  "\"unit_of_meas\":\"dBm\",\"stat_cla\":\"measurement\"," },
	{ "uptime", "Uptime", "\"dev_cla\":\"duration\","
	  "\"unit_of_meas\":\"s\",\"stat_cla\":\"total_increasing\"," },
	{ "losses", "Wi-Fi interruptions", "\"ic\":\"mdi:wifi-alert\","
	  "\"stat_cla\":\"total_increasing\"," },
	{ "reason", "Last restart", "\"ic\":\"mdi:restart-alert\"," },
	{ "zigbee", "Zigbee firmware", "\"ic\":\"mdi:zigbee\"," },
	{ "channel", "Zigbee channel", "\"ic\":\"mdi:zigbee\"," },
};

static unsigned zigbee;		/* what is sent of it */

static void publish_diag(void)
{
	char r[8] = "null", c[8] = "null", p[8] = "null", why[NAME], zb[NAME];
	int v = wlan_rssi(), ch, net = jn_joined(&ch), dbm;

	if (v)
		snprintf(r, sizeof(r), "%d", v);
	if (net > 0)
		snprintf(c, sizeof(c), "%d", ch);
	if (jn_power(&dbm) && jn_power_can())
		snprintf(p, sizeof(p), "%d", dbm);
	PUB_LOCK();
	zigbee = jn_changes();
	pub_fmt(T("dgw/%s/diag", dev_id), 0, "{\"rssi\":%s,\"uptime\":%lu,"
		"\"losses\":%u,\"reason\":\"%s\",\"zigbee\":\"%s\","
		"\"channel\":%s,\"power\":%s,\"net\":%s,\"chip\":\"%s\"}", r,
		(unsigned long)uptime_s(), wlan_losses(),
		english(start_reason(), why, sizeof(why)),
		english(jn_version_text(), zb, sizeof(zb)), c, p,
		net < 0 ? "null" : net && jn_quiet() <= 0 ? "\"ON\"" :
		"\"OFF\"", cfg.zb_on ? "ON" : "OFF");
	PUB_UNLOCK();
}

/* only there while the gateway looks for updates, called with PUB_LOCK held */
static const char *const upd_key[UPD_N] = { "firmware", "zigbee" };
static const char *const upd_name[UPD_N] = { "Firmware", "Zigbee firmware" };
static const char *const upd_topic[UPD_N] = { "update", "update_zigbee" };

static void publish_update_entity(const char *dev)
{
	int i;

	for (i = 0; i < UPD_N; i++) {
		T("homeassistant/update/dgw_%s/%s/config", dev_id, upd_key[i]);
		if (!update_url(i)[0]) {
			publish(topic, "", 1);
			continue;
		}
		pub_fmt(topic, 1, "{\"name\":\"%s\","
			"\"uniq_id\":\"dgw_%s_%s%s\","
			"\"dev_cla\":\"firmware\",\"ent_cat\":\"config\","
			"\"stat_t\":\"dgw/%s/%s\",\"cmd_t\":\"dgw/%s/cmd\","
			"\"pl_inst\":\"%s\",%s}", upd_name[i], dev_id,
			i == UPD_ZIGBEE ? "update_" : "", upd_key[i], dev_id,
			upd_topic[i], dev_id, upd_topic[i], dev);
	}
}

void mqtt_tones_changed(void)
{
	static char dev[330];

	if (!connected)
		return;
	PUB_LOCK();
	dev_block(dev, sizeof(dev));
	publish_siren(dev);
	publish_wake(dev);
	publish_update_entity(dev);
	PUB_UNLOCK();
}

static void publish_discovery(void)
{
	static char dev[330];
	char b[NAME];
	int i, n = 0;

	PUB_LOCK();
	dev_block(dev, sizeof(dev));
	for (i = 0; led_effects[i].name; i++)
		n = choice(n, english(led_effects[i].name, b, sizeof(b)));
	choice(n, english(LED_RAINBOW_NAME, b, sizeof(b)));
	pub_fmt(T("homeassistant/light/dgw_%s/light/config", dev_id), 1,
		"{\"name\":\"Light\",\"uniq_id\":\"dgw_%s_light\",\"schema\":\"json\","
		"\"cmd_t\":\"dgw/%s/light/set\",\"stat_t\":\"dgw/%s/light/state\","
		"\"brightness\":true,\"supported_color_modes\":[\"rgb\"],"
		"\"effect\":true,\"effect_list\":[%s],%s}",
		dev_id, dev_id, dev_id, list, dev);
	publish_siren(dev);
	publish_wake(dev);
	pub_fmt(T("homeassistant/sensor/dgw_%s/lux/config", dev_id), 1,
		"{\"name\":\"Illuminance\",\"uniq_id\":\"dgw_%s_lux\","
		"\"dev_cla\":\"illuminance\",\"unit_of_meas\":\"lx\","
		"\"stat_cla\":\"measurement\",\"stat_t\":\"dgw/%s/lux\",%s}",
		dev_id, dev_id, dev);
	pub_fmt(T("homeassistant/event/dgw_%s/button/config", dev_id), 1,
		"{\"name\":\"Button\",\"uniq_id\":\"dgw_%s_button\","
		"\"dev_cla\":\"button\",\"evt_typ\":[\"single\",\"double\",\"long\"],"
		"\"stat_t\":\"dgw/%s/button\",%s}",
		dev_id, dev_id, dev);
	pub_fmt(T("homeassistant/button/dgw_%s/restart/config", dev_id), 1,
		"{\"name\":\"Restart\",\"uniq_id\":\"dgw_%s_restart\","
		"\"dev_cla\":\"restart\",\"ent_cat\":\"config\","
		"\"cmd_t\":\"dgw/%s/cmd\",\"pl_prs\":\"restart\",%s}",
		dev_id, dev_id, dev);
	pub_fmt(T("homeassistant/number/dgw_%s/volume/config", dev_id), 1,
		"{\"name\":\"Volume\",\"uniq_id\":\"dgw_%s_volume\","
		"\"ent_cat\":\"config\",\"min\":0,\"max\":100,\"unit_of_meas\":\"%%\","
		"\"cmd_t\":\"dgw/%s/volume/set\",\"stat_t\":\"dgw/%s/volume\",%s}",
		dev_id, dev_id, dev_id, dev);
	for (i = 0; i < (int)(sizeof(diag) / sizeof(diag[0])); i++)
		pub_fmt(T("homeassistant/sensor/dgw_%s/%s/config", dev_id,
			  diag[i].key), 1,
			"{\"name\":\"%s\",\"uniq_id\":\"dgw_%s_%s\","
			"\"en\":false,\"ent_cat\":\"diagnostic\",%s"
			"\"stat_t\":\"dgw/%s/diag\","
			"\"val_tpl\":\"{{value_json.%s}}\",%s}",
			diag[i].name, dev_id, diag[i].key,
			diag[i].more, dev_id,
			diag[i].key, dev);
	pub_fmt(T("homeassistant/binary_sensor/dgw_%s/zigbee/config", dev_id),
		1, "{\"name\":\"Zigbee network\",\"uniq_id\":\"dgw_%s_zigbee_net\","
		"\"en\":false,\"ent_cat\":\"diagnostic\","
		"\"dev_cla\":\"connectivity\",\"stat_t\":\"dgw/%s/diag\","
		"\"val_tpl\":\"{{value_json.net}}\",%s}", dev_id, dev_id, dev);
	pub_fmt(T("homeassistant/number/dgw_%s/zigbee_power/config", dev_id), 1,
		"{\"name\":\"Zigbee transmit power\","
		"\"uniq_id\":\"dgw_%s_zigbee_power\",\"ic\":\"mdi:antenna\","
		"\"ent_cat\":\"config\",\"min\":%d,\"max\":%d,"
		"\"unit_of_meas\":\"dBm\",\"cmd_t\":\"dgw/%s/zigbee/power\","
		"\"stat_t\":\"dgw/%s/diag\","
		"\"val_tpl\":\"{{value_json.power}}\",%s}", dev_id, JN_DBM_MIN,
		JN_DBM_MAX, dev_id, dev_id, dev);
	pub_fmt(T("homeassistant/switch/dgw_%s/zigbee_chip/config", dev_id), 1,
		"{\"name\":\"Zigbee chip\",\"uniq_id\":\"dgw_%s_zigbee_chip\","
		"\"ic\":\"mdi:zigbee\",\"en\":false,\"ent_cat\":\"config\","
		"\"cmd_t\":\"dgw/%s/zigbee/on\",\"stat_t\":\"dgw/%s/diag\","
		"\"val_tpl\":\"{{value_json.chip}}\",%s}", dev_id, dev_id,
		dev_id, dev);
	publish_update_entity(dev);
	PUB_UNLOCK();
}

/* the name of the device is in the description of every entity */
void mqtt_name_changed(void)
{
	if (connected)
		publish_discovery();
}

void mqtt_publish_state(void)
{
	char b[NAME], b2[NAME];
	int i;

	if (!connected)
		return;
	PUB_LOCK();
	pub_fmt(T("dgw/%s/light/state", dev_id), 1,
		"{\"state\":\"%s\",\"brightness\":%d,\"color_mode\":\"rgb\","
		"\"color\":{\"r\":%d,\"g\":%d,\"b\":%d},\"effect\":\"%s\"}",
		led_state.on ? "ON" : "OFF", led_state.bri, led_state.r,
		led_state.g, led_state.b,
		english(led_effect_name(), b, sizeof(b)));
	publish(T("dgw/%s/siren/state", dev_id), siren_active() ? "ON" : "OFF", 1);
	pub_fmt(T("dgw/%s/volume", dev_id), 1, "%d", cfg.volume);
	pub_fmt(T("dgw/%s/wake", dev_id), 1, "{\"on\":\"%s\","
		"\"time\":\"%02d:%02d:00\",\"days\":\"%s\",\"ringing\":\"%s\","
		"\"tone\":\"%s\",\"volume\":%d,\"light\":%d,\"snooze\":%d}",
		cfg.wk_on ? "ON" : "OFF", cfg.wk_time / 60, cfg.wk_time % 60,
		english(wake_days(), b, sizeof(b)),
		wake_state() == WAKE_RING ? "ON" : "OFF",
		siren_name(wake_tone(), b2, sizeof(b2)), cfg.wk_vol, cfg.wk_light, cfg.wk_snooze);
	if (lux_value >= 0)
		pub_fmt(T("dgw/%s/lux", dev_id), 0, "%d", lux_value);
	for (i = 0; i < UPD_N; i++) {
		char p[12] = "null";
		int pct = update_percent(i);
		const char *page = update_notes(i);
		/* the same twice = no update, also in place of an older one */
		int off = i == UPD_ZIGBEE && !cfg.zb_on;

		if (!update_url(i)[0] || (!off && !update_installed(i)[0]))
			continue;
		if (pct >= 0)
			snprintf(p, sizeof(p), "%d", pct);
		pub_fmt(T("dgw/%s/%s", dev_id, upd_topic[i]), 1,
			"{\"installed_version\":\"%s\","
			"\"latest_version\":\"%s\",\"title\":\"%s\","
			"\"release_url\":%s%s%s,"
			"\"in_progress\":%s,\"update_percentage\":%s}",
			off ? "off" : update_installed(i),
			off ? "off" : update_latest(i),
			i == UPD_GW ? "Gateway firmware" : "Zigbee firmware",
			page[0] ? "\"" : "", page[0] ? page : "null",
			page[0] ? "\"" : "",
			pct >= 0 ? "true" : "false", p);
	}
	PUB_UNLOCK();
}

void mqtt_button(const char *type)
{
	if (connected) {
		PUB_LOCK();
		pub_fmt(T("dgw/%s/button", dev_id), 0, "{\"event_type\":\"%s\"}",
			type);
		PUB_UNLOCK();
	}
}

/* An empty retained message removes an entity. Used before the change to the
 * direct connection, otherwise everything would be there twice. */
void mqtt_forget(void)
{
	static const char *const t[] = {
		"light", "light", "siren", "siren", "sensor", "lux",
		"event", "button", "button", "restart", "number", "volume",
		"sensor", "rssi", "sensor", "uptime", "sensor", "losses",
		"sensor", "reason", "sensor", "zigbee", "sensor", "channel",
		"binary_sensor", "zigbee", "update", "firmware",
		"update", "zigbee", "number", "zigbee_power",
		"switch", "zigbee_chip" };
	int i;

	if (!connected)
		return;
	PUB_LOCK();
	for (i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i += 2)
		publish(T("homeassistant/%s/dgw_%s/%s/config", t[i], dev_id,
			  t[i + 1]), "", 1);
	for (i = 0; i < WAKE_N; i++)
		publish(wake_topic(i), "", 1);
	publish(T("dgw/%s/wake", dev_id), "", 1);
	publish(T("dgw/%s/light/state", dev_id), "", 1);
	publish(T("dgw/%s/siren/state", dev_id), "", 1);
	publish(T("dgw/%s/volume", dev_id), "", 1);
	publish(T("dgw/%s/update", dev_id), "", 1);
	PUB_UNLOCK();
}

/* volume_level 0..1 (float) -> 0..100 */
static int parse_level(const char *js, const char *key, int *out)
{
	const char *p = strstr(js, key);
	int v = 0, d = 0;

	if (!p)
		return -1;
	p = strchr(p, ':');
	if (!p)
		return -1;
	p++;
	while (*p == ' ')
		p++;
	if (*p == '1') {
		*out = 100;
		return 0;
	}
	if (*p != '0')
		return -1;
	p++;
	if (*p == '.') {
		p++;
		while (*p >= '0' && *p <= '9' && d < 2) {
			v = v * 10 + (*p - '0');
			d++;
			p++;
		}
		if (d == 1)
			v *= 10;
	}
	*out = v;
	return 0;
}

static void handle_light(char *msg)
{
	char st[8], fx[24];
	int v;
	const char *c;

	if (json_get_str(msg, "state", st, sizeof(st)) > 0)
		led_state.on = !strcmp(st, "ON");
	if (json_get_int(msg, "brightness", &v) == 0)
		led_state.bri = v < 0 ? 0 : (v > 255 ? 255 : v);
	c = json_get_obj(msg, "color");
	if (c) {
		led_state.rainbow = 0;
		if (json_get_int(c, "r", &v) == 0)
			led_state.r = v & 0xff;
		if (json_get_int(c, "g", &v) == 0)
			led_state.g = v & 0xff;
		if (json_get_int(c, "b", &v) == 0)
			led_state.b = v & 0xff;
	}
	if (json_get_str(msg, "effect", fx, sizeof(fx)) > 0)
		led_effect_set(fx);
	led_apply();
}

static void handle_siren(char *msg)
{
	char st[8] = "", tone[SND_NAME] = "";
	int dur = 0, vol = -1;

	if (!strcmp(msg, "ON") || !strcmp(msg, "OFF")) {
		strcpy(st, msg);
	} else {
		json_get_str(msg, "state", st, sizeof(st));
		json_get_str(msg, "tone", tone, sizeof(tone));
		json_get_int(msg, "duration", &dur);
		parse_level(msg, "\"volume_level\"", &vol);
	}
	if (!strcmp(st, "OFF")) {
		siren_stop();
	} else if (!strcmp(st, "ON") || st[0] == 0) {
		siren_start(tone[0] ? tone : "alarm", dur, vol);
	}
}

/* {"color":"red","effect":"Blink","duration":10,"brightness":100}, or with the
 * German keys from before 0.9.3 */
static void handle_signal(char *msg)
{
	char color[24] = "", fx[24] = "";
	int sec = 0, bri = -1;

	if (json_get_str(msg, "color", color, sizeof(color)) < 0)
		json_get_str(msg, "farbe", color, sizeof(color));
	if (json_get_str(msg, "effect", fx, sizeof(fx)) < 0)
		json_get_str(msg, "effekt", fx, sizeof(fx));
	if (json_get_int(msg, "duration", &sec) < 0)
		json_get_int(msg, "dauer", &sec);
	if (json_get_int(msg, "brightness", &bri) < 0)
		json_get_int(msg, "helligkeit", &bri);
	if (led_signal(color, fx, sec, bri) < 0)
		wmprintf("[mqtt] Farbe oder Effekt unbekannt\r\n");
}

static void on_message(char *t, char *msg)
{
	char base[32];
	int n = snprintf(base, sizeof(base), "dgw/%s/", dev_id);

	if (!strcmp(t, "homeassistant/status")) {
		if (!strcmp(msg, "online")) {
			publish_discovery();
			mqtt_publish_state();
		}
		return;
	}
	if (strncmp(t, base, n))
		return;
	t += n;
	if (!strcmp(t, "light/set")) {
		handle_light(msg);
	} else if (!strcmp(t, "signal")) {
		handle_signal(msg);
		return;
	} else if (!strcmp(t, "siren/set")) {
		handle_siren(msg);
	} else if (!strcmp(t, "volume/set")) {
		int v = atoi(msg);
		if (v >= 0 && v <= 100)
			cfg_set_volume(v);
	} else if (!strcmp(t, "zigbee/power")) {
		int v = atoi(msg), at = strspn(msg, "+-");
		if (msg[at] >= '0' && msg[at] <= '9' && v >= JN_DBM_MIN &&
		    v <= JN_DBM_MAX)
			jn_power_set(v);
		return;
	} else if (!strcmp(t, "zigbee/on")) {
		if (!strcmp(msg, "ON") || !strcmp(msg, "OFF"))
			jn_set_on(msg[1] == 'N');
		return;
	} else if (!strncmp(t, "wake/", 5)) {
		wake_set(t + 5, msg);
	} else if (!strcmp(t, "cmd")) {
		if (!strcmp(msg, "restart")) {
			restart_note(WHY_BUTTON);
			reboot_later(500);
		} else if (!strcmp(msg, "update")) {
			update_install(UPD_GW, 0);
		} else if (!strcmp(msg, "update_zigbee")) {
			update_install(UPD_ZIGBEE, 0);
		} else if (!strcmp(msg, "jn_reset")) {
			static char m[80];

			jn_restart(m, sizeof(m));	/* not while it is flashed */
		}
		return;
	} else {
		return;
	}
	mqtt_publish_state();
}

static int resolve(const char *host, struct sockaddr_in *sa)
{
	struct hostent *he;

	memset(sa, 0, sizeof(*sa));
	sa->sin_family = AF_INET;
	sa->sin_port = htons(cfg.mqtt_port);
	if (inet_aton(host, &sa->sin_addr))
		return 0;
	he = lwip_gethostbyname(host);
	if (!he || !he->h_addr_list[0])
		return -1;
	memcpy(&sa->sin_addr, he->h_addr_list[0], 4);
	return 0;
}

static int do_connect(void)
{
	struct sockaddr_in sa;
	MQTTPacket_connectData cd = MQTTPacket_connectData_initializer;
	char cid[24], will_t[40];
	unsigned char sp, rc;
	int len;

	if (resolve(cfg.mqtt_host, &sa) < 0) {
		wmprintf("[mqtt] %s nicht aufloesbar\r\n", cfg.mqtt_host);
		return -1;
	}
	sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return -1;
	if (lwip_connect(sock, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		wmprintf("[mqtt] Verbindung zu %s:%d fehlgeschlagen\r\n",
			 cfg.mqtt_host, cfg.mqtt_port);
		goto fail;
	}
	snprintf(cid, sizeof(cid), "dgw_%s", dev_id);
	snprintf(will_t, sizeof(will_t), "dgw/%s/status", dev_id);
	cd.MQTTVersion = 4;
	cd.clientID.cstring = cid;
	cd.keepAliveInterval = 60;
	cd.cleansession = 1;
	cd.willFlag = 1;
	cd.will.topicName.cstring = will_t;
	cd.will.message.cstring = "offline";
	cd.will.retained = 1;
	if (cfg.mqtt_user[0]) {
		cd.username.cstring = cfg.mqtt_user;
		cd.password.cstring = cfg.mqtt_pass;
	}
	len = MQTTSerialize_connect(txbuf, sizeof(txbuf), &cd);
	if (len <= 0 || sock_write(txbuf, len) < 0)
		goto fail;
	if (MQTTPacket_read(rxbuf, sizeof(rxbuf), sock_getfn) != CONNACK ||
	    MQTTDeserialize_connack(&sp, &rc, rxbuf, sizeof(rxbuf)) != 1 ||
	    rc != 0) {
		wmprintf("[mqtt] Anmeldung abgelehnt (rc %d)\r\n", rc);
		goto fail;
	}
	{
		static char t1[40], t2[40], t3[40], t4[40], t5[40], t6[40], t7[40];
		MQTTString f[8] = { MQTTString_initializer, MQTTString_initializer,
				    MQTTString_initializer,
				    MQTTString_initializer, MQTTString_initializer,
				    MQTTString_initializer, MQTTString_initializer,
				    MQTTString_initializer };
		int q[8] = { 0 };
		snprintf(t1, sizeof(t1), "dgw/%s/light/set", dev_id);
		snprintf(t2, sizeof(t2), "dgw/%s/siren/set", dev_id);
		snprintf(t3, sizeof(t3), "dgw/%s/cmd", dev_id);
		snprintf(t4, sizeof(t4), "dgw/%s/volume/set", dev_id);
		f[0].cstring = t1;
		f[1].cstring = t2;
		f[2].cstring = t3;
		f[3].cstring = t4;
		f[4].cstring = "homeassistant/status";
		snprintf(t5, sizeof(t5), "dgw/%s/signal", dev_id);
		f[5].cstring = t5;
		snprintf(t6, sizeof(t6), "dgw/%s/wake/+", dev_id);
		f[6].cstring = t6;
		snprintf(t7, sizeof(t7), "dgw/%s/zigbee/+", dev_id);
		f[7].cstring = t7;
		len = MQTTSerialize_subscribe(txbuf, sizeof(txbuf), 0, pkt_id++,
					      8, f, q);
		if (len <= 0 || sock_write(txbuf, len) < 0)
			goto fail;
	}
	connected = 1;
	wmprintf("[mqtt] verbunden mit %s:%d\r\n", cfg.mqtt_host, cfg.mqtt_port);
	PUB_LOCK();
	publish(T("dgw/%s/status", dev_id), "online", 1);
	PUB_UNLOCK();
	publish_discovery();
	mqtt_publish_state();
	publish_diag();
	return 0;
fail:
	lwip_close(sock);
	sock = -1;
	return -1;
}

static os_thread_t mqtt_thread;
static os_thread_stack_define(mqtt_stack, 4096);

static void mqtt_main(os_thread_arg_t arg)
{
	uint32_t last_ping = 0, last_lux = 0, last_diag, last_rx, now;
	int last_lux_val = -1, backoff = 5;

	while (1) {
		if (!dev_ip[0] || !cfg.mqtt_host[0]) {
			os_thread_sleep(os_msec_to_ticks(2000));
			continue;
		}
		if (do_connect() < 0) {
			os_thread_sleep(os_msec_to_ticks(backoff * 1000));
			if (backoff < 60)
				backoff *= 2;
			continue;
		}
		backoff = 5;
		last_ping = last_lux = last_diag = last_rx =
			os_ticks_to_msec(os_ticks_get());
		while (connected) {
			fd_set rs;
			struct timeval tv = { 1, 0 };
			FD_ZERO(&rs);
			FD_SET(sock, &rs);
			int r = lwip_select(sock + 1, &rs, NULL, NULL, &tv);
			now = os_ticks_to_msec(os_ticks_get());
			if (r > 0) {
				int type = MQTTPacket_read(rxbuf, sizeof(rxbuf),
							   sock_getfn);
				if (type < 0) {
					wmprintf("[mqtt] Verbindung verloren\r\n");
					break;
				}
				last_rx = now;
				if (type == PUBLISH) {
					unsigned char dup, ret;
					int qos, plen;
					unsigned short id;
					MQTTString tn;
					unsigned char *payload;
					static char tbuf[96], mbuf[512];
					if (MQTTDeserialize_publish(&dup, &qos, &ret, &id,
								    &tn, &payload, &plen,
								    rxbuf,
								    sizeof(rxbuf)) == 1) {
						int tl = tn.lenstring.len;
						if (tl >= (int)sizeof(tbuf))
							tl = sizeof(tbuf) - 1;
						memcpy(tbuf, tn.lenstring.data, tl);
						tbuf[tl] = 0;
						if (plen >= (int)sizeof(mbuf))
							plen = sizeof(mbuf) - 1;
						memcpy(mbuf, payload, plen);
						mbuf[plen] = 0;
						on_message(tbuf, mbuf);
					}
				}
			} else if (r < 0) {
				break;
			}
			/* the broker has to answer our ping */
			if (now - last_rx > 100000) {
				wmprintf("[mqtt] Broker antwortet nicht\r\n");
				break;
			}
			if (now - last_ping > 30000) {
				int len;
				os_mutex_get(&tx_mutex, OS_WAIT_FOREVER);
				len = MQTTSerialize_pingreq(txbuf, sizeof(txbuf));
				r = sock_write(txbuf, len);
				os_mutex_put(&tx_mutex);
				if (r < 0)
					break;
				last_ping = now;
			}
			if (now - last_diag > 60000 ||
			    zigbee != jn_changes()) {
				if (zigbee != jn_changes())
					mqtt_publish_state();
				publish_diag();
				last_diag = now;
			}
			if (lux_value >= 0 &&
			    (now - last_lux > 60000 ||
			     (now - last_lux > 5000 &&
			      abs(lux_value - last_lux_val) > 1 + last_lux_val / 10))) {
				PUB_LOCK();
				pub_fmt(T("dgw/%s/lux", dev_id), 0, "%d", lux_value);
				PUB_UNLOCK();
				last_lux_val = lux_value;
				last_lux = now;
			}
		}
		os_mutex_get(&tx_mutex, OS_WAIT_FOREVER);
		connected = 0;
		lwip_close(sock);
		sock = -1;
		os_mutex_put(&tx_mutex);
		os_thread_sleep(os_msec_to_ticks(3000));
	}
}

void mqtt_start(void)
{
	static int started;

	if (started)
		return;
	started = 1;
	if (os_mutex_create(&tx_mutex, "mqtt", OS_MUTEX_INHERIT) != WM_SUCCESS ||
	    os_mutex_create(&pub_mutex, "mqttpub", OS_MUTEX_INHERIT) != WM_SUCCESS)
		return;
	os_thread_create(&mqtt_thread, "mqtt", mqtt_main, NULL, &mqtt_stack,
			 OS_PRIO_2);
}
