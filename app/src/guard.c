/* What the gateway notices by itself, once per second from the sensor thread:
 * - night: the ring and the sounds are quieter while the room is dark
 * - warning (off by default): light and sound when the WLAN or Home Assistant
 *   is gone. That also shows a jammer: many short interruptions in a row count
 *   as well. Nobody can stop a jammer from here, but it does not stay unseen.
 * - the button ends a sound and switches the light, Home Assistant or not
 * - keeps an eye on the times for the alarm clock and the update check
 */
#include <string.h>
#include <stdio.h>
#include "dgw.h"

#define ARM_MS     60000	/* warn only after a minute of connection */
#define CALM_MS    30000	/* all well again after this time */
#define LOSSES     3		/* this many interruptions ... */
#define LOSSES_MS  120000	/* ... in this time are a warning at once */
#define DARK_S     30		/* the room has to stay dark that long */
#define LIT_MS     (10 * 60 * 1000)	/* with the ring on: look this often */

/* ---- night ---- */

static volatile int night;

int night_active(void)
{
	return cfg.night && night;
}

int night_percent(int percent)
{
	return night_active() ? percent : 100;
}

/* The light of the ring falls on the sensor. While it is on, it goes out for
 * a moment every ten minutes for one look at the room. */
static void night_step(uint32_t now)
{
	static uint32_t lit_at, dark_at;
	static int n, lit;
	int v, limit = night ? cfg.night_lx * 3 / 2 + 1 : cfg.night_lx;

	if (!cfg.night) {
		night = 0;
		n = lit = 0;
		return;
	}
	if (led_lit()) {
		n = 0;
		dark_at = now;
		if (lit && now - lit_at < LIT_MS)
			return;
		lit = 1;
		lit_at = now;
		led_pause(1);
		os_thread_sleep(os_msec_to_ticks(60));
		v = lux_cal(read_lux());
		led_pause(0);
		if (v >= 0)
			night = v < limit;
		return;
	}
	lit = 0;
	if (now - dark_at < 2000)
		return;
	v = lux_cal(read_lux());
	if (v < 0 || (v < limit) == night) {
		n = 0;
	} else if (++n >= DARK_S) {
		night = !night;
		n = 0;
		wmprintf("[dgw] Nacht %d, Helligkeit %d\r\n", night, v);
	}
}

/* ---- warning ---- */

static volatile int link_up;
static volatile unsigned losses;
static volatile uint32_t loss_at[LOSSES];	/* 0 = long ago */
static volatile int seen;	/* somebody has pressed the button */
static int warning;		/* WARN_... */
static int by_us;		/* the sound is ours */

unsigned wlan_losses(void)
{
	return losses;
}

int warn_state(void)
{
	return warning;
}

/* from the WLAN events */
void guard_link(int up)
{
	if (link_up && !up && !rebooting) {
		loss_at[losses % LOSSES] =
			os_ticks_to_msec(os_ticks_get()) | 1;
		losses++;
	}
	link_up = up;
}

/* ---- the button, also without Home Assistant ---- */

/* it goes down: 1 = that was to end a warning or a sound, nothing else */
int button_ends(void)
{
	int ends = warning && !seen;

	if (ends)
		seen = 1;
	if (wake_button()) {
		ends = 1;
	} else if (cfg.btn_stop && siren_active()) {
		siren_stop();
		ends = 1;
	}
	if (ends)
		wmprintf("[dgw] Taster: beendet\r\n");
	return ends;
}

/* n short presses are over */
void button_press(int n)
{
	if (n == 1 && cfg.btn_light) {
		led_state.on = !led_state.on;
		if (led_state.on && !led_state.rainbow &&
		    !(led_state.r | led_state.g | led_state.b))
			led_state.r = led_state.g = led_state.b = 255;
		if (led_state.on && !led_state.bri)
			led_state.bri = 255;
		led_apply();
		ha_state_changed();
	}
	button_event(n >= 2 ? "double" : "single");
}

static void warn_end(void)
{
	led_warn(0);
	if (by_us && siren_active() && wake_state() != WAKE_RING)
		siren_stop();
	by_us = 0;
}

static int jammed(uint32_t now)
{
	int i, n = 0;

	for (i = 0; i < LOSSES; i++) {
		if (loss_at[i] && (int32_t)(now - loss_at[i]) > LOSSES_MS)
			loss_at[i] = 0;
		n += loss_at[i] != 0;
	}
	return n == LOSSES;
}

static void warn_step(uint32_t now)
{
	static uint32_t link_at, ha_at, up_at, ha_up_at;
	static int armed, ha_armed, had, had_ha, quiet;
	int up = link_up, w = WARN_NONE;
	int ha = cfg.ha_direct ? api_clients() > 0 : mqtt_connected();

	if (up != had) {	/* since when it is as it is */
		had = up;
		link_at = now;
		if (up)
			up_at = now;
	}
	ha = ha && up;
	if (ha != had_ha) {
		had_ha = ha;
		ha_at = now;
		if (ha)
			ha_up_at = now;
	}
	if (up && now - up_at > ARM_MS)
		armed = 1;
	if (ha && now - ha_up_at > ARM_MS)
		ha_armed = 1;
	if (!cfg.warn || rebooting) {
		if (warning)
			warn_end();
		warning = WARN_NONE;
		return;
	}
	if (armed && jammed(now))
		w = WARN_JAM;
	else if (armed && !up && now - link_at >= cfg.warn_wlan * 1000u)
		w = WARN_WLAN;
	else if (ha_armed && up && !ha && now - ha_at >= cfg.warn_ha * 1000u &&
		 now - link_at >= cfg.warn_ha * 1000u)
		w = WARN_HA;

	if (w && !warning) {
		wmprintf("[dgw] Warnung %d\r\n", w);
		warning = w;
		seen = quiet = 0;
		led_warn(1);
		if (cfg.warn_sec > 0 && !siren_active()) {
			siren_start(cfg.warn_tone, cfg.warn_sec, cfg.volume);
			by_us = 1;
		}
	} else if (w && w < warning) {
		warning = w;	/* it is worse than it looked at first */
	}
	if (warning && seen && !quiet) {
		quiet = 1;
		warn_end();
	}
	/* over once everything has been fine for a while */
	if (warning && !w && up && now - up_at > CALM_MS &&
	    (warning != WARN_HA || ha)) {
		warning = WARN_NONE;
		warn_end();
	}
}

void guard_step(uint32_t now)
{
	night_step(now);
	warn_step(now);
	clock_step();
	wake_step(now);
	update_step(now);
}
