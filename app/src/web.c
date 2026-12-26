/* Web interface of the DGNWG02LM firmware.
 *
 * Station mode: own small HTTP/1.0 server on port 80, one client at a time.
 *   GET  /              page (status, settings, tests, updates)
 *   GET  /status        JSON status
 *   GET  /diag          text for troubleshooting (no passwords in it)
 *   GET  /log           last output of the firmware with the new SDK, also of the
 *                       other bank
 *   GET  /tones         JSON list of the built-in and own tones
 *   POST /config        settings (x-www-form-urlencoded)
 *   POST /ha/forget-key deletes the key of the encrypted connection
 *   POST /ota           Marvell firmware image, raw body -> other bank
 *   POST /jn5169        JN5169 firmware, raw body (?eeprom=1 erases EEPROM)
 *   POST /jn5169/info   chip info of the JN5169
 *   GET  /jn5169/net    is the Zigbee chip in a network, version of its firmware
 *   POST /jn5169/pair   forget the Zigbee network, look for an open one
 *   POST /jn5169/reset  restart the Zigbee chip
 *   POST /update/check, /update/install   update from the stored address,
 *        ?what=zigbee for the Zigbee chip
 *   POST /factory?tones=1&wlan=1   all settings as new, also the tones and WLAN
 *   POST /test/signal?color=&fx=&sec=&bri=
 *   POST /reboot, /rollback, /test/led?r=&g=&b=&bri=&rainbow=&fx=&on=,
 *        /test/siren?tone=&sec= (without sec: once), /test/stop
 *   POST /tone?name=    own tone, raw body: 22050 Hz, mono, 16 bit little endian
 *   POST /tone/delete?slot=
 *   Every POST needs the header "X-DGW: 1": a foreign web page cannot set it
 *   without a CORS preflight that this server never allows (CSRF guard).
 *   With a web password set, every request needs HTTP Basic auth
 *   (any user name). Without one, the address in the browser has to be the
 *   IP address or a name of the gateway: a foreign web page whose own name
 *   suddenly points here (DNS rebinding) gets nothing.
 *
 * Setup mode (setup WLAN): every address shows the setup page, which sends the
 *   WLAN data to POST /sys/network. GET /sys/scan lists the networks.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <lwip/sockets.h>
#include "dgw.h"

#define CHUNK 2048

static char hbuf[1536];
static uint8_t body[CHUNK];
static char hdr_out[256];
#ifdef DGW_MINI
static char js[600];
#else
static char js[3900];
#endif

struct req {
	int fd;
	char method[8];
	char path[48];
	char query[96];
	int clen;
	int xdgw;
	int auth_ok;
	int foreign;		/* called by a name that is not ours */
	uint32_t start;
	char *pre;		/* body bytes already received with the header */
	int pre_len;
};

/* the pages: app/web, converted by tools/make_page.py. The big one is packed with
 * gzip, every browser unpacks it. */
#define HTML "text/html; charset=utf-8"
#ifdef DGW_MINI
#include "page_mini.h"
#define PAGE_TYPE HTML
#define PAGE_LEN (sizeof(page) - 1)
#else
#include "page.h"
#define PAGE_TYPE HTML "\r\nContent-Encoding: gzip"
#define PAGE_LEN sizeof(page)
#endif

/* ------------------------------------------------------------------ */
/* helpers                                                            */

#define REQUEST_MS 15000	/* for a request without the file in an upload */
#define UPLOAD_MS (15 * 60 * 1000)

static uint32_t ms(void)
{
	return os_ticks_to_msec(os_ticks_get());
}

/* One client at a time: a request that comes in byte by byte must not block
 * the others for longer than max ms altogether. */
static int rx(const struct req *r, void *b, int n, int max)
{
	int left = max - (int)(ms() - r->start);

	if (left <= 0)
		return -1;
	if (left > REQUEST_MS)
		left = REQUEST_MS;
	lwip_setsockopt(r->fd, SOL_SOCKET, SO_RCVTIMEO, &left, sizeof(left));
	return lwip_recv(r->fd, b, n, 0);
}

static int send_all(int fd, const void *b, int n)
{
	return net_send(fd, b, n, 10000);
}

static const char *reason(int code)
{
	switch (code) {
	case 200: return "OK";
	case 400: return "Bad Request";
	case 401: return "Unauthorized";
	case 403: return "Forbidden";
	case 404: return "Not Found";
	case 409: return "Conflict";
	case 411: return "Length Required";
	case 413: return "Payload Too Large";
	case 431: return "Request Header Fields Too Large";
	default:  return "Internal Server Error";
	}
}

static void send_resp(int fd, int code, const char *ctype, const char *b,
		      int len)
{
	int n = snprintf(hdr_out, sizeof(hdr_out),
			 "HTTP/1.0 %d %s\r\nContent-Type: %s\r\n"
			 "Content-Length: %d\r\nCache-Control: no-store\r\n"
			 "X-Frame-Options: DENY\r\nConnection: close\r\n%s\r\n",
			 code, reason(code), ctype, len,
			 code == 401 ?
			 "WWW-Authenticate: Basic realm=\"DGNWG02LM\"\r\n" : "");
	if (send_all(fd, hdr_out, n) == 0 && len > 0)
		send_all(fd, b, len);
}

/* writes a JSON string literal (with quotes) */
static int jstr(char *o, int ol, const char *s)
{
	int n = 0;

	if (ol < 3)
		return 0;
	o[n++] = '"';
	for (; *s && n < ol - 8; s++) {
		unsigned char c = *s;
		if (c == '"' || c == '\\') {
			o[n++] = '\\';
			o[n++] = c;
		} else if (c < 0x20) {
			n += snprintf(o + n, ol - n, "\\u%04x", c);
		} else {
			o[n++] = c;
		}
	}
	o[n++] = '"';
	o[n] = 0;
	return n;
}

static void send_msg(int fd, int code, int ok, const char *msg)
{
	int n = snprintf(js, sizeof(js), "{\"ok\":%d,\"msg\":", ok);
	n += jstr(js + n, sizeof(js) - n - 2, msg);
	js[n++] = '}';
	js[n] = 0;
	send_resp(fd, code, "application/json", js, n);
}

static int lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

/* case-insensitive "line starts with name:" -> pointer to the value */
static const char *hdr_value(const char *line, const char *name)
{
	while (*name) {
		if (lower(*line) != *name)
			return NULL;
		line++;
		name++;
	}
	if (*line != ':')
		return NULL;
	line++;
	while (*line == ' ' || *line == '\t')
		line++;
	return line;
}

static int b64val(int c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;
	if (c >= '0' && c <= '9')
		return c - '0' + 52;
	if (c == '+')
		return 62;
	if (c == '/')
		return 63;
	return -1;
}

static int b64dec(const char *in, char *out, int ol)
{
	int n = 0, bits = 0, v;
	uint32_t acc = 0;

	for (; *in && *in != '\r' && *in != '='; in++) {
		v = b64val(*in);
		if (v < 0)
			return -1;
		acc = (acc << 6) | v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (n >= ol - 1)
				return -1;
			out[n++] = (char)(acc >> bits);
		}
	}
	out[n] = 0;
	return n;
}

static int check_auth(const char *v)
{
	static char dec[160];
	char *colon;
	int i, diff = 0, pl;

	if (lower(v[0]) != 'b' || lower(v[1]) != 'a' || lower(v[2]) != 's' ||
	    lower(v[3]) != 'i' || lower(v[4]) != 'c' || v[5] != ' ')
		return 0;
	if (b64dec(v + 6, dec, sizeof(dec)) < 0)
		return 0;
	colon = strchr(dec, ':');
	if (!colon)
		return 0;
	colon++;
	pl = strlen(cfg.web_pass);
	if ((int)strlen(colon) != pl)
		return 0;
	for (i = 0; i < pl; i++)
		diff |= colon[i] ^ cfg.web_pass[i];
	return diff == 0;
}

/* Is this Host header a name of the gateway? IP address, name without a dot, a
 * domain that exists only at home, or its own name with any domain. */
static int host_ours(const char *v)
{
	static const char *const home[] = { ".local", ".lan", ".home", ".internal",
		".home.arpa", ".localdomain", ".fritz.box" };
	char own[8 + sizeof(dev_id)];
	const char *names[2] = { host_name(), own };
	int n = strcspn(v, ":"), i, k, l, dot;

	while (n && v[n - 1] == ' ')
		n--;
	dot = strcspn(v, ".");
	if (dot >= n || (int)strspn(v, "0123456789.") >= n)
		return 1;
	for (i = 0; i < (int)(sizeof(home) / sizeof(home[0])); i++) {
		l = strlen(home[i]);
		for (k = 0; k < l && k < n &&
		     lower(v[n - 1 - k]) == home[i][l - 1 - k]; k++)
			;
		if (k == l)
			return 1;
	}
	snprintf(own, sizeof(own), "dgw-%s", dev_id);
	for (i = 0; i < 2; i++) {
		for (k = 0; k < dot && lower(v[k]) == lower(names[i][k]); k++)
			;
		if (k == dot && !names[i][k])
			return 1;
	}
	return 0;
}

/* reads header; returns 0 or HTTP error code */
static int read_request(struct req *r)
{
	int got = 0, n;
	char *end = NULL, *line, *nl, *sp;

	while (!end) {
		if (got >= (int)sizeof(hbuf) - 1)
			return 431;
		n = rx(r, hbuf + got, sizeof(hbuf) - 1 - got, REQUEST_MS);
		if (n <= 0)
			return -1;
		got += n;
		hbuf[got] = 0;
		end = strstr(hbuf, "\r\n\r\n");
	}
	*end = 0;
	r->pre = end + 4;
	r->pre_len = got - (r->pre - hbuf);

	/* request line */
	sp = strchr(hbuf, ' ');
	if (!sp || sp - hbuf >= (int)sizeof(r->method))
		return 400;
	memcpy(r->method, hbuf, sp - hbuf);
	r->method[sp - hbuf] = 0;
	line = sp + 1;
	sp = strchr(line, ' ');
	nl = strstr(line, "\r\n");
	if (!sp || (nl && sp > nl))
		return 400;
	*sp = 0;
	{
		char *q = strchr(line, '?');
		if (q) {
			*q++ = 0;
			strncpy(r->query, q, sizeof(r->query) - 1);
		}
		if (strlen(line) >= sizeof(r->path))
			return 404;
		strcpy(r->path, line);
	}
	line = nl ? nl + 2 : NULL;

	/* headers */
	while (line && *line) {
		const char *v;
		nl = strstr(line, "\r\n");
		if (nl)
			*nl = 0;
		if ((v = hdr_value(line, "content-length")))
			r->clen = atoi(v);
		else if ((v = hdr_value(line, "x-dgw")))
			r->xdgw = 1;
		else if ((v = hdr_value(line, "host")))
			r->foreign = !host_ours(v);
		else if ((v = hdr_value(line, "authorization")))
			r->auth_ok = check_auth(v) ? 1 : -1;
		line = nl ? nl + 2 : NULL;
	}
	return 0;
}

/* small body (form data) into body[] */
static int read_small_body(struct req *r)
{
	int got, n;

	if (r->clen < 0 || r->clen >= (int)sizeof(body))
		return -1;
	got = r->pre_len < r->clen ? r->pre_len : r->clen;
	memcpy(body, r->pre, got);
	while (got < r->clen) {
		n = rx(r, body + got, r->clen - got, REQUEST_MS);
		if (n <= 0)
			return -1;
		got += n;
	}
	body[got] = 0;
	return 0;
}

/* ------------------------------------------------------------------ */
/* handlers                                                           */

#ifdef DGW_MINI
static void h_status(int fd)
{
	static char bank[96];
	int n;

	fw_bank_info(bank, sizeof(bank));
	n = snprintf(js, sizeof(js), "{\"version\":\"%s\",\"ip\":\"%s\","
		     "\"host\":\"%s\",\"uptime\":%lu,\"bank\":\"%s\",\"start\":\"%s\"}",
		     DGW_NAME, dev_ip, host_name(),
		     (unsigned long)uptime_s(), bank,
		     start_reason());
	send_resp(fd, 200, "application/json", js, n);
}

static void h_wlan(int fd)
{
	psm_set_single("network", "configured", "0");
	psm_set_single("dgw", "setup_tmp", "0");
	send_msg(fd, 200, 1, "Das Gateway startet mit dem Einrichtungs-WLAN");
	restart_note(WHY_SETUP);
	reboot_later(1500);
}
#else
static void h_status(int fd)
{
	static char bank[96];
	struct clock now;
	int n, i;

	fw_bank_info(bank, sizeof(bank));
	n = snprintf(js, sizeof(js), "{\"version\":\"%s\",\"id\":\"%s\","
		     "\"ip\":\"%s\",\"uptime\":%lu,\"mqtt\":%d,\"api\":%d,"
		     "\"enc\":%d,"
		     "\"net\":%d,\"lux\":%d,\"raw\":%d,"
		     "\"siren\":%d,\"snd\":%d,\"hz\":%d,\"confirmed\":%d,\"jn_busy\":%d,"
		     "\"led\":{\"on\":%d,\"bri\":%d,\"r\":%d,\"g\":%d,"
		     "\"b\":%d,\"fx\":\"%s\",\"rainbow\":%d},\"wake\":%d,"
		     "\"bank\":",
		     DGW_VERSION, dev_id, dev_ip,
		     (unsigned long)uptime_s(), mqtt_connected(),
		     api_clients(), api_encrypted(), stream_state(), lux_value, lux_smooth, siren_active(), audio_result(), audio_rate(), cfg.confirmed, jn_busy != 0,
		     led_state.on, led_state.bri, led_state.r, led_state.g,
		     led_state.b, led_effects[led_state.fx].key, led_state.rainbow,
		     wake_state());
	n += jstr(js + n, sizeof(js) - n, bank);
	n += snprintf(js + n, sizeof(js) - n, ",\"tts\":");
	n += jstr(js + n, sizeof(js) - n, stream_last());
	n += snprintf(js + n, sizeof(js) - n,
		      ",\"cfg\":{\"ha_direct\":%d,\"mqtt_host\":",
		      cfg.ha_direct);
	n += jstr(js + n, sizeof(js) - n, cfg.mqtt_host);
	n += snprintf(js + n, sizeof(js) - n, ",\"mqtt_port\":%d,\"mqtt_user\":",
		      cfg.mqtt_port);
	n += jstr(js + n, sizeof(js) - n, cfg.mqtt_user);
	n += snprintf(js + n, sizeof(js) - n,
		      ",\"mqtt_pass_set\":%d,\"web_pass_set\":%d,"
		      "\"volume\":%d,\"key_set\":%d,\"setup_auto\":%d,"
		      "\"night\":%d,\"night_lx\":%d,\"night_led\":%d,"
		      "\"night_vol\":%d,\"btn_stop\":%d,\"btn_light\":%d,"
		      "\"lux_raw\":%d,\"lux_ref\":%d,"
		      "\"warn\":%d,\"warn_wlan\":%d,"
		      "\"warn_ha\":%d,\"warn_sec\":%d,\"warn_tone\":",
		      cfg.mqtt_pass[0] != 0, cfg.web_pass[0] != 0,
		      cfg.volume, cfg.api_key_set, cfg.setup_auto, cfg.night,
		      cfg.night_lx, cfg.night_led, cfg.night_vol,
		      cfg.btn_stop, cfg.btn_light, cfg.lux_raw, cfg.lux_ref,
		      cfg.warn,
		      cfg.warn_wlan, cfg.warn_ha, cfg.warn_sec);
	n += jstr(js + n, sizeof(js) - n, cfg.warn_tone);
	n += snprintf(js + n, sizeof(js) - n, ",\"upd_git\":%d,\"upd_url\":",
		      cfg.upd_git);
	n += jstr(js + n, sizeof(js) - n, cfg.upd_url);
	n += snprintf(js + n, sizeof(js) - n, ",\"upd_zb\":");
	n += jstr(js + n, sizeof(js) - n, cfg.upd_zb);
	n += snprintf(js + n, sizeof(js) - n, ",\"wk_on\":%d,\"wk_time\":%d,"
		      "\"wk_days\":%d,\"wk_vol\":%d,\"wk_light\":%d,"
		      "\"wk_snooze\":%d,\"wk_tone\":", cfg.wk_on, cfg.wk_time,
		      cfg.wk_days, cfg.wk_vol, cfg.wk_light, cfg.wk_snooze);
	n += jstr(js + n, sizeof(js) - n, cfg.wk_tone);
	n += snprintf(js + n, sizeof(js) - n, ",\"ntp\":");
	n += jstr(js + n, sizeof(js) - n, cfg.ntp);
	n += snprintf(js + n, sizeof(js) - n, ",\"tz\":");
	n += jstr(js + n, sizeof(js) - n, cfg.tz);
	n += snprintf(js + n, sizeof(js) - n, ",\"zb_dbm\":%d,\"dev_name\":",
		      cfg.zb_dbm);
	n += jstr(js + n, sizeof(js) - n, cfg.dev_name);
	n += snprintf(js + n, sizeof(js) - n, ",\"hostname\":\"%s\"},"
		      "\"host\":\"%s\",\"host_def\":\"%s\"", cfg.hostname,
		      host_name(), host_default());
	n += snprintf(js + n, sizeof(js) - n, ",\"rssi\":%d,\"losses\":%u,"
		      "\"dark\":%d,\"warning\":%d,\"start\":", wlan_rssi(),
		      wlan_losses(), night_active(), warn_state());
	n += jstr(js + n, sizeof(js) - n, start_reason());
	if (!clock_local(clock_now(), &now))
		n += snprintf(js + n, sizeof(js) - n, ",\"time\":\"%04d-%02d"
			      "-%02d %02d:%02d\"", now.year, now.month, now.day,
			      now.hour, now.min);
	if (!clock_local(wake_next(), &now))
		n += snprintf(js + n, sizeof(js) - n, ",\"next\":\"%04d-%02d"
			      "-%02d %02d:%02d\"", now.year, now.month, now.day,
			      now.hour, now.min);
	for (i = 0; i < UPD_N; i++) {	/* gateway, Zigbee chip */
		n += snprintf(js + n, sizeof(js) - n, "%s{\"new\":%d,"
			      "\"pct\":%d,\"ver\":\"%s\",\"msg\":",
			      i ? "," : ",\"upd\":[", update_available(i),
			      update_percent(i), update_latest(i));
		n += jstr(js + n, sizeof(js) - n, update_result(i));
		n += snprintf(js + n, sizeof(js) - n, "}");
	}
	n += snprintf(js + n, sizeof(js) - n, "],\"repo\":\"%s\",\"notes\":"
		      "\"%s\"}", update_repo(), update_notes(UPD_GW));
	if (n >= (int)sizeof(js))
		n = sizeof(js) - 1;
	send_resp(fd, 200, "application/json", js, n);
}

/* What a lux meter shows. lux_ref alone = now, 0 = only the curve of sensor.c. With
 * lux_raw both come from a saved file. */
static int set_lux(void)
{
	static char v[12];
	int ref, raw = lux_smooth;

	if (form_get((char *)body, "lux_ref", v, sizeof(v)) || !v[0])
		return 0;
	ref = cfg_int(atoi(v), 0, LUX_REF);
	if (!form_get((char *)body, "lux_raw", v, sizeof(v)))
		raw = atoi(v);
	else if (ref && (raw < LUX_LOW || raw > LUX_HIGH || led_lit()))
		return -1;
	cfg_lux(raw, ref);
	lux_value = lux_cal(lux_smooth);
	return 0;
}

static void h_factory(struct req *r)
{
	static char v[4];
	int i;

	if (update_busy()) {
		send_msg(r->fd, 409, 0, "Gerade wird ein Update installiert");
		return;
	}
	if (!cfg.ha_direct)
		mqtt_forget();
	cfg_factory();
	for (i = 0; !form_get(r->query, "tones", v, sizeof(v)) && i < SND_SLOTS; i++)
		snd_delete(i);
	if (!form_get(r->query, "wlan", v, sizeof(v))) {
		psm_set_single("network", "configured", "0");
		psm_set_single("network", "ssid", "");
		psm_set_single("network", "passphrase", "");
		psm_set_single("dgw", "setup_tmp", "0");
	}
	send_msg(r->fd, 200, 1, "Zur\303\274ckgesetzt, Neustart ...");
	restart_note(WHY_FACTORY);
	reboot_later(1500);
}

static void h_config(struct req *r)
{
	static char v[CFG_STR], url[CFG_URL], msg[160];
	const struct { const char *key; int *to, lo, hi; } num[] = {
		{ "setup_auto", &cfg.setup_auto, 0, 1 },
		{ "night", &cfg.night, 0, 1 },
		{ "night_lx", &cfg.night_lx, 1, LUX_REF },
		{ "night_led", &cfg.night_led, 0, 100 },
		{ "night_vol", &cfg.night_vol, 0, 100 },
		{ "btn_stop", &cfg.btn_stop, 0, 1 },
		{ "btn_light", &cfg.btn_light, 0, 1 },
		{ "warn", &cfg.warn, 0, 1 },
		{ "upd_git", &cfg.upd_git, 0, 1 },
		{ "warn_wlan", &cfg.warn_wlan, 10, 600 },
		{ "warn_ha", &cfg.warn_ha, 30, 7200 },
		{ "warn_sec", &cfg.warn_sec, 0, 600 },
		{ "wk_on", &cfg.wk_on, 0, 1 },
		{ "wk_time", &cfg.wk_time, 0, 24 * 60 - 1 },
		{ "wk_days", &cfg.wk_days, 0, 0x7f },
		{ "wk_vol", &cfg.wk_vol, 0, 100 },
		{ "wk_light", &cfg.wk_light, 0, WAKE_LIGHT },
		{ "wk_snooze", &cfg.wk_snooze, 0, WAKE_SNOOZE },
		{ "zb_dbm", &cfg.zb_dbm, JN_DBM_MIN, JN_DBM_MAX } };
	static const struct { const char *key, *name; int max; } text[] = {
		{ "mqtt_host", "Der MQTT-Server", CFG_STR },
		{ "mqtt_user", "Der MQTT-Benutzer", CFG_STR },
		{ "mqtt_pass", "Das MQTT-Passwort", CFG_STR },
		{ "web_pass", "Das Web-Passwort", CFG_STR },
		{ "ntp", "Der Zeitserver", CFG_STR },
		{ "dev_name", "Der Name", CFG_NAME },
		{ "upd_url", "Die Adresse der Datei", CFG_URL },
		{ "upd_zb", "Die Adresse der Zigbee-Datei", CFG_URL } };
	const struct { const char *key; char *to; } link[UPD_N] = {
		{ "upd_url", cfg.upd_url }, { "upd_zb", cfg.upd_zb } };
	int restart = 0, n, relist = 0, had[UPD_N], git = cfg.upd_git;
	int renamed = 0, dbm = cfg.zb_dbm;
	unsigned i;

	if (read_small_body(r) < 0) {
		send_msg(r->fd, 400, 0, "Formular zu gross");
		return;
	}
	/* before anything is taken over */
	for (i = 0; i < sizeof(text) / sizeof(text[0]); i++)
		if (form_get((char *)body, text[i].key, url, text[i].max) < -1) {
			snprintf(msg, sizeof(msg), "%s darf h\303\266ch"
				 "stens %d Zeichen lang sein (Umlaute z\303\244"
				 "hlen doppelt) und keine Steuerzeichen enthalten",
				 text[i].name, text[i].max - 1);
			send_msg(r->fd, 400, 0, msg);
			return;
		}
	for (i = 0; i < UPD_N; i++)
		if (!form_get((char *)body, link[i].key, url, sizeof(url)) &&
		    url[0] && strncmp(url, "http://", 7) &&
		    strncmp(url, "https://", 8)) {
			send_msg(r->fd, 400, 0, "Die Adresse beginnt nicht mit "
				 "http:// oder https://");
			return;
		}
	n = form_get((char *)body, "hostname", v, sizeof(v));
	if (n < -1 || (!n && v[0] && !host_ok(v))) {
		send_msg(r->fd, 400, 0, "Der Hostname darf h\303\266chstens 32 "
			 "Zeichen haben, nur Buchstaben ohne Umlaute, Ziffern "
			 "und Bindestriche, am Anfang und Ende keinen "
			 "Bindestrich");
		return;
	}
	if (!form_get((char *)body, "dev_name", v, sizeof(v)) && v[0] &&
	    !text_ok(v)) {
		send_msg(r->fd, 400, 0, "Der Name darf nicht mit einem "
			 "Leerzeichen anfangen und keine geraden "
			 "Anf\303\274hrungszeichen und Backslashs enthalten");
		return;
	}
	if (!form_get((char *)body, "tz", v, sizeof(v)) && clock_zone(v) < 0) {
		send_msg(r->fd, 400, 0, "Die Zeitzone ist nicht lesbar, sie sieht "
			 "so aus: " CLOCK_ZONE);
		return;
	}
	if (set_lux() < 0) {
		send_msg(r->fd, 400, 0, "Daf\303\274r ist es zu dunkel oder zu hell, "
			 "oder der Ring leuchtet. Schalte ihn aus und "
			 "\303\244ndere das Licht, bis der Rohwert zwischen "
			 "250 und 4000 liegt");
		return;
	}
	for (i = 0; i < UPD_N; i++)
		had[i] = update_url(i)[0] != 0;
#define FORM_STR(key, field)						\
	do {								\
		if (!form_get((char *)body, key, v, sizeof(v)) &&	\
		    strcmp(v, cfg.field)) {				\
			strcpy(cfg.field, v);				\
			restart = 1;					\
		}							\
	} while (0)
	FORM_STR("hostname", hostname);
	FORM_STR("mqtt_host", mqtt_host);
	FORM_STR("mqtt_user", mqtt_user);
	if (!form_get((char *)body, "mqtt_port", v, sizeof(v))) {
		int p = atoi(v);
		if (p > 0 && p < 65536 && p != cfg.mqtt_port) {
			cfg.mqtt_port = p;
			restart = 1;
		}
	}
	if (!form_get((char *)body, "ha_direct", v, sizeof(v)) &&
	    (v[0] == '1') != cfg.ha_direct) {
		if (!cfg.ha_direct)
			mqtt_forget();
		cfg.ha_direct = v[0] == '1';
		restart = 1;
	}
	if (!form_get((char *)body, "mqtt_pass_clear", v, sizeof(v))) {
		if (cfg.mqtt_pass[0])
			restart = 1;
		cfg.mqtt_pass[0] = 0;
	} else if (!form_get((char *)body, "mqtt_pass", v, sizeof(v)) && v[0] &&
		   strcmp(v, cfg.mqtt_pass)) {
		strcpy(cfg.mqtt_pass, v);
		restart = 1;
	}
	if (!form_get((char *)body, "web_pass_clear", v, sizeof(v)))
		cfg.web_pass[0] = 0;
	else if (!form_get((char *)body, "web_pass", v, sizeof(v)) && v[0])
		strcpy(cfg.web_pass, v);
	if (!form_get((char *)body, "volume", v, sizeof(v))) {
		int vol = atoi(v);
		cfg.volume = vol < 0 ? 0 : vol > 100 ? 100 : vol;
	}
#undef FORM_STR
	for (i = 0; i < sizeof(num) / sizeof(num[0]); i++)
		if (!form_get((char *)body, num[i].key, v, sizeof(v)) && v[0])
			*num[i].to = cfg_int(atoi(v), num[i].lo, num[i].hi);
	if (!form_get((char *)body, "warn_tone", v, sizeof(v)) &&
	    strlen(v) < sizeof(cfg.warn_tone) && siren_find(v) >= 0)
		strcpy(cfg.warn_tone, v);
	if (!form_get((char *)body, "wk_tone", v, sizeof(v)) &&
	    strlen(v) < sizeof(cfg.wk_tone) && siren_find(v) >= 0)
		strcpy(cfg.wk_tone, v);
	if (!form_get((char *)body, "ntp", v, sizeof(v)) && strcmp(v, cfg.ntp)) {
		strcpy(cfg.ntp, v);
		clock_server();
	}
	for (i = 0; i < UPD_N; i++) {
		if (form_get((char *)body, link[i].key, url, sizeof(url)))
			strcpy(url, link[i].to);
		if (strcmp(url, link[i].to) ||
		    (!url[0] && git != cfg.upd_git)) {
			strcpy(link[i].to, url);
			update_changed(i);
		}
		relist |= had[i] != (update_url(i)[0] != 0);
	}
	if (!form_get((char *)body, "dev_name", v, CFG_NAME) &&
	    strcmp(v, cfg.dev_name)) {
		strcpy(cfg.dev_name, v);
		renamed = 1;
	}
	if (relist)
		ha_tones_changed();	/* the entity comes or goes */
	cfg_save();
	if (renamed)
		ha_name_changed();
	if (dbm != cfg.zb_dbm)
		jn_power_set(cfg.zb_dbm);
	if (!form_get((char *)body, "wk_time", v, sizeof(v)))
		wake_changed();
	if (restart) {
		send_msg(r->fd, 200, 1, "Gespeichert, Neustart ...");
		restart_note(WHY_CONFIG);
		reboot_later(1500);
	} else {
		send_msg(r->fd, 200, 1, "Gespeichert");
	}
}

/* deletes the key of the connection to Home Assistant */
static void h_forget_key(int fd)
{
	api_forget_key();
	send_msg(fd, cfg.api_key_set ? 500 : 200, !cfg.api_key_set,
		 cfg.api_key_set ? "Speichern fehlgeschlagen" :
		 "Schluessel geloescht, Home Assistant fragt jetzt nach");
}

static void h_tones(int fd)
{
	int i, n, first = 1;

	n = snprintf(js, sizeof(js), "{\"tones\":[");
	for (i = 0; i < TONES; i++)
		n += snprintf(js + n, sizeof(js) - n,
			      "%s{\"key\":\"%s\",\"name\":\"%s\"}", i ? "," : "",
			      siren_tones[i].key, siren_tones[i].name);
	n += snprintf(js + n, sizeof(js) - n, "],\"slots\":%d,\"rate\":%d,"
		      "\"max\":%d,\"own\":[", snd_slots(), SND_RATE,
		      snd_max_samples());
	for (i = 0; i < SND_SLOTS; i++) {
		if (!own_tones[i].samples)
			continue;
		n += snprintf(js + n, sizeof(js) - n, "%s{\"slot\":%d,\"ms\":%lu,"
			      "\"name\":\"%s\"}", first ? "" : ",", i,
			      (unsigned long)(own_tones[i].samples / 441 * 20),
			      own_tones[i].name);
		first = 0;
	}
	n += snprintf(js + n, sizeof(js) - n, "]}");
	send_resp(fd, 200, "application/json", js, n);
}

static void h_net(int fd)
{
	int ch, n, dbm;
	const char *net = jn_net(&ch);

	n = snprintf(js, sizeof(js), "{\"net\":\"%s\",\"ch\":%d,\"ver\":\"%s\"",
		     net, ch, jn_version_text());
	if (jn_power(&dbm) && strcmp(net, "none") && strcmp(net, "busy"))
		n += snprintf(js + n, sizeof(js) - n, ",\"dbm\":%d,\"can\":%d",
			      dbm, jn_power_can());
	n += snprintf(js + n, sizeof(js) - n, "}");
	send_resp(fd, 200, "application/json", js, n);
}

#endif /* DGW_MINI */

/* the three kinds of files that can be uploaded */
enum { UP_OTA, UP_JN, UP_TONE };

#ifdef DGW_MINI
#define up_begin(r, kind, msg, len) ota_begin((r)->clen, msg, len)
#define up_data(kind, d, n, msg, len) ota_data(d, n, msg, len)
#define up_end(kind, msg, len) ota_end(msg, len)
#define up_abort(kind) ota_abort()
#define ha_tones_changed() ((void)0)
#else

static int up_begin(struct req *r, int kind, char *msg, int len)
{
	static char v[SND_NAME * 3 + 1];

	v[0] = 0;
	switch (kind) {
	case UP_JN:
		form_get(r->query, "eeprom", v, sizeof(v));
		return jn_flash_begin(r->clen, v[0] == '1', msg, len);
	case UP_TONE:
		form_get(r->query, "name", v, sizeof(v));
		return snd_begin(r->clen, v, msg, len);
	default:
		return ota_begin(r->clen, msg, len);
	}
}

static int up_data(int kind, const uint8_t *d, uint32_t n, char *msg, int len)
{
	return kind == UP_JN ? jn_flash_data(d, n, msg, len) :
	       kind == UP_TONE ? snd_data(d, n, msg, len) :
	       ota_data(d, n, msg, len);
}

static int up_end(int kind, char *msg, int len)
{
	return kind == UP_JN ? jn_flash_end(msg, len) :
	       kind == UP_TONE ? snd_end(msg, len) : ota_end(msg, len);
}

static void up_abort(int kind)
{
	if (kind == UP_JN)
		jn_flash_abort();
	else if (kind == UP_TONE)
		snd_abort();
	else
		ota_abort();
}

#endif

static void h_upload(struct req *r, int kind)
{
	static char msg[160];
	int got = 0, n, rc;

	msg[0] = 0;
	if (r->clen <= 0) {
		send_msg(r->fd, 411, 0, "Content-Length fehlt");
		return;
	}
	rc = up_begin(r, kind, msg, sizeof(msg));
	if (rc) {
		send_msg(r->fd, 400, 0, msg[0] ? msg : "Start fehlgeschlagen");
		return;
	}
	if (kind != UP_TONE)
		led_status(2);
	if (r->pre_len > 0) {
		n = r->pre_len < r->clen ? r->pre_len : r->clen;
		rc = up_data(kind, (uint8_t *)r->pre, n, msg, sizeof(msg));
		got = n;
	}
	while (rc == 0 && got < r->clen) {
		int want = r->clen - got;

		alive(ALIVE_WEB);
		if (want > CHUNK)
			want = CHUNK;
		n = rx(r, body, want, UPLOAD_MS);
		if (n <= 0) {
			snprintf(msg, sizeof(msg), "Upload bei %d Bytes abgebrochen",
				 got);
			rc = -1;
			break;
		}
		rc = up_data(kind, body, n, msg, sizeof(msg));
		got += n;
	}
	if (rc == 0)
		rc = up_end(kind, msg, sizeof(msg));
	else
		up_abort(kind);
	if (kind != UP_TONE)
		led_status(rc ? 3 : 0);
	if (rc) {
		send_msg(r->fd, 400, 0, msg[0] ? msg : "Fehler");
		return;
	}
	send_msg(r->fd, 200, 1, msg);
	if (kind == UP_OTA) {
		restart_note(WHY_UPDATE);
		reboot_later(2000);
	} else if (kind == UP_TONE)
		ha_tones_changed();
}

#ifndef DGW_MINI
static void h_diag(int fd)
{
	int n = snprintf((char *)body, sizeof(body),
			 "DGNWG02LM %s, Laufzeit %lu s, Speicher frei %d, "
			 "mindestens %d\n", DGW_VERSION,
			 (unsigned long)uptime_s(),
			 (int)os_get_free_size(), heap_min());

	fw_bank_info((char *)body + n, 100);
	n = strlen((char *)body);
	n += snprintf((char *)body + n, sizeof(body) - n, "\n");
	n += snprintf((char *)body + n, sizeof(body) - n,
		      "Home Assistant: %s, verbunden %d, "
		      "Schluessel %s, verschluesselt %d\n",
		      cfg.ha_direct ? "direkt" : "MQTT",
		      cfg.ha_direct ? api_clients() : mqtt_connected(),
		      cfg.api_key_set ? "ja" : "nein", api_encrypted());
	n += crash_diag((char *)body + n, sizeof(body) - n);
	n += snprintf((char *)body + n, sizeof(body) - n,
		      "Lichtsensor: Rohwert %d, ADC bei 0,5: %d, bei 2: %d\n",
		      lux_smooth, lux_adc[0], lux_adc[1]);
	n += audio_diag((char *)body + n, sizeof(body) - n);
	n += stream_diag((char *)body + n, sizeof(body) - n);
	n += jn_diag((char *)body + n, sizeof(body) - n);
	send_resp(fd, 200, "text/plain; charset=utf-8", (char *)body, n);
}

static void h_test(struct req *r)
{
	static char v[16];

	if (!strcmp(r->path, "/test/led")) {
		/* every value is optional: color, brightness, effect and
		 * on/off can be changed one by one */
		int c[3] = { led_state.r, led_state.g, led_state.b };
		const char *k[3] = { "r", "g", "b" };
		int i, on = 1, fx;

		if (!form_get(r->query, "fx", v, sizeof(v))) {
			fx = led_effect_find(v);
			if (fx < 0) {
				send_msg(r->fd, 400, 0, "Effekt unbekannt");
				return;
			}
			led_state.fx = fx;
		}
		for (i = 0; i < 3; i++)
			if (!form_get(r->query, k[i], v, sizeof(v))) {
				c[i] = atoi(v) & 0xff;
				led_state.rainbow = 0;
			}
		if (!form_get(r->query, "rainbow", v, sizeof(v)))
			led_state.rainbow = atoi(v) != 0;
		if (!form_get(r->query, "bri", v, sizeof(v))) {
			int bri = atoi(v);
			led_state.bri = bri < 1 ? 1 : bri > 255 ? 255 : bri;
		}
		if (!form_get(r->query, "on", v, sizeof(v)))
			on = atoi(v) != 0;
		led_state.on = on && (c[0] || c[1] || c[2] ||
				     led_state.rainbow);
		if (led_state.on) {	/* off keeps the last color */
			led_state.r = c[0];
			led_state.g = c[1];
			led_state.b = c[2];
		}
		if (led_state.on && led_state.bri == 0)
			led_state.bri = 255;
		led_apply();
		ha_state_changed();
		send_msg(r->fd, 200, 1, "LED gesetzt");
	} else if (!strcmp(r->path, "/test/siren")) {
		static char tone[SND_NAME * 3 + 1];
		int sec = TONE_ONCE;
		if (form_get(r->query, "tone", tone, sizeof(tone)))
			strcpy(tone, "alarm");
		if (siren_find(tone) < 0) {
			send_msg(r->fd, 404, 0, "Ton unbekannt");
			return;
		}
		if (!form_get(r->query, "sec", v, sizeof(v)))
			sec = atoi(v);
		if (sec < 1 || sec > 30)
			sec = TONE_ONCE;
		siren_start(tone, sec, cfg.volume);
		ha_state_changed();
		send_msg(r->fd, 200, 1, "Ton laeuft");
	} else if (!strcmp(r->path, "/test/signal")) {
		static char color[24], fx[24];
		int sec = 0, bri = -1;

		color[0] = fx[0] = 0;
		form_get(r->query, "color", color, sizeof(color));
		form_get(r->query, "fx", fx, sizeof(fx));
		if (!form_get(r->query, "sec", v, sizeof(v)))
			sec = atoi(v);
		if (!form_get(r->query, "bri", v, sizeof(v)))
			bri = atoi(v);
		if (led_signal(color, fx, sec, bri) < 0)
			send_msg(r->fd, 400, 0, "Farbe oder Effekt unbekannt");
		else
			send_msg(r->fd, 200, 1, "Signal l\303\244uft");
	} else if (!strcmp(r->path, "/test/lux")) {
		int n = luxtest_json(js, sizeof(js));

		if (n < 0)
			send_msg(r->fd, 500, 0, "Der Lichtsensor antwortet nicht");
		else
			send_resp(r->fd, 200, "application/json", js, n);
	} else if (!strcmp(r->path, "/test/wake")) {
		wake_try(form_get(r->query, "on", v, sizeof(v)) || v[0] != '0');
		send_msg(r->fd, 200, 1, "Wecker");
	} else if (!strcmp(r->path, "/test/stop")) {
		siren_stop();
		ha_state_changed();
		send_msg(r->fd, 200, 1, "gestoppt");
	} else {
		send_msg(r->fd, 404, 0, "unbekannt");
	}
}

static int upd_what(struct req *r)
{
	static char v[8];

	return !form_get(r->query, "what", v, sizeof(v)) &&
	       !strcmp(v, "zigbee") ? UPD_ZIGBEE : UPD_GW;
}

#endif /* DGW_MINI */

/* ---- setup WLAN: this server answers there too, mw320/src/wlan.c has the WLAN ---- */

int wlan_list_json(char *out, int size);
int wlan_try(const char *ssid, const char *key, int security);
static int in_setup;

static void h_setup(struct req *r)
{
	static char js[1600], ssid[33], key[65];
	int sec = 0;

	setup_used();
	if (!strcmp(r->path, "/sys/scan")) {
		send_resp(r->fd, 200, "application/json", js,
			  wlan_list_json(js, sizeof(js)));
	} else if (!strcmp(r->path, "/sys/network") && !strcmp(r->method, "POST")) {
		if (read_small_body(r) < 0 ||
		    json_get_str((char *)body, "ssid", ssid, sizeof(ssid)) <= 0 ||
		    json_get_int((char *)body, "security", &sec) < 0) {
			send_msg(r->fd, 400, 0, "Angaben fehlen");
			return;
		}
		key[0] = 0;
		json_get_str((char *)body, "key", key, sizeof(key));
		if (wlan_try(ssid, key, sec) < 0)
			send_msg(r->fd, 400, 0, "Das Passwort hat mindestens 8 Zeichen. "
				 "Passt es, laeuft gerade noch ein Versuch");
		else
			send_msg(r->fd, 200, 1, "Verbinde ...");
		memset(key, 0, sizeof(key));
		memset(body, 0, sizeof(body));
	} else {
		/* also for every other address. Phones ask for one after joining
		 * and show the page when the answer is not theirs. */
		send_resp(r->fd, 200, HTML, setup_page, sizeof(setup_page) - 1);
	}
}

static void handle(struct req *r)
{
	int get = !strcmp(r->method, "GET");
	int post = !strcmp(r->method, "POST");
	static char msg[200];

	if (in_setup) {
		h_setup(r);
		return;
	}
	if (cfg.web_pass[0] && r->auth_ok != 1) {
		if (r->auth_ok)		/* slows down trying passwords */
			os_thread_sleep(os_msec_to_ticks(500));
		send_msg(r->fd, 401, 0, "Passwort erforderlich");
		return;
	}
	if (!cfg.web_pass[0] && r->foreign) {
		send_msg(r->fd, 403, 0, "Das Gateway kennt diese Adresse nicht. "
			 "Bitte die IP-Adresse oder den Hostnamen benutzen, oder "
			 "ein Web-Passwort setzen, dann geht jede Adresse. / "
			 "The gateway does not know this address. Please use "
			 "its IP address or its hostname, or set a web "
			 "password, then every address works.");
		return;
	}
	if (post && !r->xdgw) {
		send_msg(r->fd, 403, 0, "X-DGW-Header fehlt");
		return;
	}
	if (get && !strcmp(r->path, "/")) {
		send_resp(r->fd, 200, PAGE_TYPE, (const char *)page, PAGE_LEN);
	} else if (get && !strcmp(r->path, "/status")) {
		h_status(r->fd);
#ifdef DGW_MINI
	} else if (post && !strcmp(r->path, "/wlan")) {
		h_wlan(r->fd);
#else
	} else if (get && !strcmp(r->path, "/diag")) {
		h_diag(r->fd);
	} else if (get && !strcmp(r->path, "/log")) {
		send_resp(r->fd, 200, "text/plain; charset=utf-8", (char *)body,
			  log_text((char *)body, sizeof(body)));
	} else if (get && !strcmp(r->path, "/tones")) {
		h_tones(r->fd);
	} else if (post && !strcmp(r->path, "/tone")) {
		h_upload(r, UP_TONE);
	} else if (post && !strcmp(r->path, "/tone/delete")) {
		int rc = form_get(r->query, "slot", msg, sizeof(msg)) ||
			 !msg[0] ? -1 : snd_delete(atoi(msg));
		send_msg(r->fd, rc ? 400 : 200, rc == 0,
			 rc ? "Loeschen fehlgeschlagen" : "Ton geloescht");
		ha_tones_changed();
	} else if (get && !strcmp(r->path, "/jn5169/net")) {
		h_net(r->fd);
	} else if (post && !strcmp(r->path, "/jn5169/pair")) {
		int rc = jn_pair(msg, sizeof(msg));
		send_msg(r->fd, rc ? 500 : 200, rc == 0, msg);
	} else if (post && !strcmp(r->path, "/jn5169/reset")) {
		int rc = jn_restart(msg, sizeof(msg));
		send_msg(r->fd, rc ? 500 : 200, rc == 0, msg);
	} else if (post && !strcmp(r->path, "/jn5169/info")) {
		int rc = jn_info(msg, sizeof(msg));
		send_msg(r->fd, 200, rc == 0, msg);
	} else if (post && !strcmp(r->path, "/config")) {
		h_config(r);
	} else if (post && !strcmp(r->path, "/ha/forget-key")) {
		h_forget_key(r->fd);
	} else if (post && !strcmp(r->path, "/update/check")) {
		int what = upd_what(r), ok = update_url(what)[0] != 0;
		update_check(what);
		send_msg(r->fd, ok ? 200 : 400, ok,
			 ok ? "Suche ..." : "Keine Adresse gespeichert");
	} else if (post && !strcmp(r->path, "/update/install")) {
		char v[4] = "";
		int what = upd_what(r), ok;
		form_get(r->query, "eeprom", v, sizeof(v));
		update_install(what, v[0] == '1');
		ok = update_percent(what) >= 0;
		send_msg(r->fd, ok ? 200 : 400, ok,
			 ok ? "Installiere ..." : "Geht gerade nicht");
	} else if (post && !strcmp(r->path, "/factory")) {
		h_factory(r);
#endif
	} else if (post && !strcmp(r->path, "/ota")) {
		h_upload(r, UP_OTA);
#ifndef DGW_MINI
	} else if (post && !strcmp(r->path, "/jn5169")) {
		h_upload(r, UP_JN);
#endif
	} else if (post && !strcmp(r->path, "/reboot")) {
		send_msg(r->fd, 200, 1, "Neustart ...");
		restart_note(WHY_BUTTON);
		reboot_later(1000);
	} else if (post && !strcmp(r->path, "/rollback")) {
		int rc = fw_switch_to_other(msg, sizeof(msg));
		send_msg(r->fd, rc ? 400 : 200, rc == 0, msg);
		if (rc == 0) {
#ifdef DGW_MINI		/* it comes back here when it does not work */
			psm_set_single("dgw", "bootcnt", "0");
			psm_set_single("dgw", "rollback", "0");
			cfg_set_confirmed(0);
#endif
			restart_note(WHY_BANK);
			reboot_later(1500);
		}
#ifndef DGW_MINI
	} else if (post && !strncmp(r->path, "/test/", 6)) {
		h_test(r);
#endif
	} else {
		send_msg(r->fd, 404, 0, "nicht gefunden");
	}
}

/* Browsers open spare connections and send nothing on them. They wait in this
 * list until a request arrives, so they cannot block the other ones. */
#define WAITING 4
#define SPARE_MS 20000
static struct { int fd; uint32_t since; } wait_c[WAITING];

static void one_request(int fd)
{
	struct req r;
	int rc;

	memset(&r, 0, sizeof(r));
	r.fd = fd;
	r.start = ms();
	rc = read_request(&r);
	if (rc > 0)
		send_msg(fd, rc, 0, "Fehler in der Anfrage");
	else if (rc == 0)
		handle(&r);
	lwip_close(fd);
}

static void serve(int ls)
{
	struct timeval tv = { 2, 0 };
	fd_set rd;
	int i, max = ls, old = 0, n;
	uint32_t now;

	alive(ALIVE_WEB);
	FD_ZERO(&rd);
	FD_SET(ls, &rd);
	for (i = 0; i < WAITING; i++) {
		if (!wait_c[i].since)
			continue;
		FD_SET(wait_c[i].fd, &rd);
		if (wait_c[i].fd > max)
			max = wait_c[i].fd;
	}
	n = lwip_select(max + 1, &rd, NULL, NULL, &tv);
	if (n < 0) {
		os_thread_sleep(os_msec_to_ticks(100));
		FD_ZERO(&rd);
	}
#ifndef DGW_MINI
	if (n == 0)		/* nobody is waiting */
		jn_poll();
#endif
	for (i = 0; i < WAITING; i++)
		if (n > 0 && wait_c[i].since && FD_ISSET(wait_c[i].fd, &rd)) {
			wait_c[i].since = 0;
			one_request(wait_c[i].fd);
		}
	now = ms() | 1;		/* 0 = free entry */
	for (i = 0; i < WAITING; i++)
		if (wait_c[i].since && (n < 0 || now - wait_c[i].since > SPARE_MS)) {
			wait_c[i].since = 0;
			lwip_close(wait_c[i].fd);
		}
	if (n > 0 && FD_ISSET(ls, &rd)) {
		struct sockaddr_in sa;
		socklen_t sl = sizeof(sa);
		int fd = lwip_accept(ls, (struct sockaddr *)&sa, &sl);

		if (fd < 0)
			return;
		for (i = 0; i < WAITING; i++) {
			if (!wait_c[i].since) {
				old = i;
				break;
			}
			if (now - wait_c[i].since > now - wait_c[old].since)
				old = i;
		}
		if (wait_c[old].since)
			lwip_close(wait_c[old].fd);
		wait_c[old].fd = fd;
		wait_c[old].since = now;
	}
}

static os_thread_t web_thread;
static os_thread_stack_define(web_stack, 4096);

static void web_main(os_thread_arg_t arg)
{
	struct sockaddr_in sa;
	int ls, one = 1;

	while (1) {
		ls = lwip_socket(AF_INET, SOCK_STREAM, 0);
		if (ls < 0) {
			os_thread_sleep(os_msec_to_ticks(2000));
			continue;
		}
		lwip_setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		memset(&sa, 0, sizeof(sa));
		sa.sin_family = AF_INET;
		sa.sin_port = htons(80);
		sa.sin_addr.s_addr = htonl(INADDR_ANY);
		if (lwip_bind(ls, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
		    lwip_listen(ls, 4) == 0)
			break;
		wmprintf("[web] Port 80 belegt, neuer Versuch\r\n");
		lwip_close(ls);
		os_thread_sleep(os_msec_to_ticks(2000));
	}
	wmprintf("[web] http://%s/\r\n", dev_ip);

	while (1)
		serve(ls);
}

void web_start(void)
{
	static int started;

	if (started)
		return;
	started = 1;
	os_thread_create(&web_thread, "web", web_main, NULL, &web_stack,
			 OS_PRIO_3);
}

void web_setup_handlers(void)
{
	in_setup = 1;
	strcpy(dev_ip, "192.168.10.1");
	web_start();
}
