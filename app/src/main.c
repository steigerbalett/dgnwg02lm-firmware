/* DGNWG02LM custom firmware for the Marvell 88MW300 of the Xiaomi Gateway 2.
 *
 * - RGB LED ring and speaker in Home Assistant, either directly with the
 *   protocol of ESPHome (light, media player for speech, tones) or by MQTT
 * - lux sensor and button as sensor + event
 * - JN5169 runs its own Zigbee router firmware; this firmware only powers it
 *   and can flash it (web page)
 * - web page with OTA into the other firmware bank
 *
 * Fallback: after an update the flag dgw.confirmed is 0. The new firmware
 * sets it to 1 once it has run for a minute with WLAN. Until then it still
 * falls back to the other bank: if WLAN does not come within 10 minutes, or
 * if it starts four times without ever confirming (a crash loop). dgw.rollback
 * = 1 then prevents switching back and forth while the router is down.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <mdev_gpio.h>
#include "dgw.h"

#define SETUP_SSID "DGNWG02LM"
#define SETUP_PASS "gateway2setup"	/* WPA2 passphrase of the setup AP */
#define ROLLBACK_MS (10 * 60 * 1000)

int app_psm_init(void);
void web_setup_handlers(void);
void wm_wlan_start(char *ssid, char *pass);

static int setup_mode;
static volatile int wifi_up;

#ifndef DGW_MINI
static int psm_int(const char *mod, const char *key, int def)
{
	char b[12];

	if (psm_get_single(mod, key, b, sizeof(b)) != WM_SUCCESS || !b[0])
		return def;
	return atoi(b);
}
#endif

/* The router may give out another address without a new connection. */
void wlan_check_ip(void)
{
	char ip[16] = "";

	if (app_network_ip_get(ip) != WM_SUCCESS || !ip[0] ||
	    !strcmp(ip, "0.0.0.0") || !strcmp(ip, dev_ip))
		return;
	wmprintf("[dgw] neue Adresse %s\r\n", ip);
	strncpy(dev_ip, ip, sizeof(dev_ip) - 1);
#ifndef DGW_MINI
	if (cfg.ha_direct)
		mdns_start();	/* joins and announces again */
#endif
}

static void set_dev_id(void)
{
	uint8_t mac[6];

	if (wlan_get_mac_address(mac) == WM_SUCCESS)
		snprintf(dev_id, sizeof(dev_id), "%02x%02x%02x", mac[3], mac[4],
			 mac[5]);
}

/* ---- WLAN events, called by mw320/src/wlan.c ---- */

static void start_confirm(void);

void wlan_event_normal_connected(void *data)
{
	char ip[16];

	if (setup_mode) {
		/* provisioning done: start clean, so that port 80 is ours */
		wmprintf("[dgw] WLAN eingerichtet, Neustart\r\n");
		setup_done();
		restart_note(WHY_NEW_WLAN);
		reboot_later(10000);
		return;
	}
	ip[0] = 0;
	app_network_ip_get(ip);
	strncpy(dev_ip, ip, sizeof(dev_ip) - 1);
	set_dev_id();
	wmprintf("[dgw] verbunden, IP %s, ID %s\r\n", dev_ip, dev_id);
	wifi_up = 1;
	alive_wlan(1);
	start_confirm();
#ifdef DGW_MINI
	led_status(7);		/* green: here is something to do */
#else
	led_status(0);
#endif
	web_start();
#ifndef DGW_MINI
	guard_link(1);
	stream_init();
	if (cfg.ha_direct) {
		api_start();
		mdns_start();
	} else {
		mqtt_start();
	}
#endif
}

void wlan_event_normal_link_lost(void *data)
{
	wmprintf("[dgw] WLAN-Verbindung verloren\r\n");
	wifi_up = 0;
	alive_wlan(0);
#ifndef DGW_MINI
	guard_link(0);
#endif
	led_status(1);
}

void wlan_event_normal_connect_failed(void *data)
{
	wmprintf("[dgw] WLAN-Verbindung fehlgeschlagen\r\n");
	led_status(3);
}

/* ---- automatic fallback to the other bank ---- */

static os_thread_t cf_thread;
static os_thread_stack_define(cf_stack, 1536);

/* confirms the firmware once it has run a minute with WLAN, not at once, so a
 * crash right after connecting still falls back */
static void cf_main(os_thread_arg_t arg)
{
	int n = 0;

	while (n < 60) {
		os_thread_sleep(os_msec_to_ticks(1000));
		n += wifi_up;
	}
	if (!cfg.confirmed) {
		cfg_set_confirmed(1);
		psm_set_single("dgw", "rollback", "0");
		psm_set_single("dgw", "bootcnt", "0");
		wmprintf("[dgw] Firmware bestaetigt\r\n");
	}
	os_thread_self_complete(NULL);
}

static void start_confirm(void)
{
	static int started;

	if (cfg.confirmed || started)
		return;
	started = 1;
	os_thread_create(&cf_thread, "confirm", cf_main, NULL, &cf_stack,
			 OS_PRIO_3);
}

#ifndef DGW_MINI	/* that one is the way out, it never gives up by itself */
static os_thread_t rb_thread;
static os_thread_stack_define(rb_stack, 1536);

static void rb_main(os_thread_arg_t arg)
{
	static char msg[120];

	os_thread_sleep(os_msec_to_ticks(ROLLBACK_MS));
	if (!cfg.confirmed) {
		wmprintf("[dgw] 10 min ohne WLAN nach Update: Rueckfall\r\n");
		psm_set_single("dgw", "rollback", "1");
		if (fw_switch_to_other(msg, sizeof(msg)) == 0) {
			wmprintf("[dgw] %s\r\n", msg);
			restart_note(WHY_FALLBACK);
			reboot_later(500);
		} else {
			wmprintf("[dgw] Rueckfall nicht moeglich: %s\r\n", msg);
		}
	}
	os_thread_self_complete(NULL);
}

/* after an update: falls back when the new firmware does not work.
 * 1 = the other bank is active, restarts */
static int check_update(void)
{
	static char msg[120];
	int bc = psm_int("dgw", "bootcnt", 0) + 1;
	char s[8];

	snprintf(s, sizeof(s), "%d", bc);
	psm_set_single("dgw", "bootcnt", s);
	if (psm_int("dgw", "rollback", 0)) {
		wmprintf("[dgw] nach Rueckfall gestartet, kein weiterer "
			 "Bankwechsel\r\n");
	} else if (bc >= 4) {
		/* started several times without ever confirming: the new
		 * firmware does not run, go back to the old bank */
		wmprintf("[dgw] %dx ohne Bestaetigung gestartet: "
			 "Rueckfall\r\n", bc);
		psm_set_single("dgw", "rollback", "1");
		if (fw_switch_to_other(msg, sizeof(msg)) == 0) {
			wmprintf("[dgw] %s\r\n", msg);
			restart_note(WHY_FALLBACK);
			reboot_later(500);
			return 1;
		}
		wmprintf("[dgw] Rueckfall nicht moeglich: %s\r\n", msg);
	} else {
		os_thread_create(&rb_thread, "rollback", rb_main, NULL,
				 &rb_stack, OS_PRIO_3);
	}
	return 0;
}
#else
#define check_update() 0
#endif

int main(void)
{
	/* the web password also protects the setup WLAN, if it is long enough:
	 * otherwise somebody could jam the WLAN and then take over */
	char *pass = SETUP_PASS;

	wmstdio_init(UART0_ID, 0);
	wmprintf("\r\n[dgw] DGNWG02LM Firmware " DGW_NAME
		 " (" __DATE__ " " __TIME__ ")\r\n");
	gpio_drv_init();
#ifndef DGW_MINI
	jn_hold();
#endif
	if (app_psm_init() != WM_SUCCESS)
		wmprintf("[dgw] PSM nicht verfuegbar\r\n");
	crash_init();
	part_init();
	cfg_load();
	led_init();
	button_init();
	/* as early as possible, so it also helps if something below crashes */
	if (button_other_bank()) {
		restart_note(WHY_BANK);
		reboot_later(500);
		return 0;
	}
	led_status(1);
	strcpy(dev_id, "000000");
#ifndef DGW_MINI
	clock_init();
	wake_init();
	snd_init();
	jn_init();
	audio_init();
#endif
	sensor_start();

	setup_mode = setup_state();
	if (setup_mode) {
		wmprintf("[dgw] kein WLAN eingerichtet: Setup-WLAN \"%s-xxxx\", "
			 "http://192.168.10.1/\r\n", SETUP_SSID);
		if (strlen(cfg.web_pass) >= 8)
			pass = cfg.web_pass;
		led_status(setup_mode == SETUP_SHORT ? 6 : 2);
		setup_start(setup_mode == SETUP_SHORT);
		web_setup_handlers();
	} else if (!cfg.confirmed && check_update()) {
		return 0;	/* reboots, no WLAN start */
	}

	/* not in the setup mode, that may wait as long as it takes */
	if (!setup_mode)
		alive_start();
	wm_wlan_start(SETUP_SSID, pass);
	return setup_mode;	/* for mw320/src/start.c */
}
