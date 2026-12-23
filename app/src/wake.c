/* The alarm clock: light that slowly gets brighter, then a tone. It runs on the
 * gateway, so it also rings while Home Assistant or the WLAN is gone. Only after
 * a power cut somebody has to tell the time again (clock.c).
 *
 * The sensor thread does the work, once per second. The others only change the
 * settings and leave a wish. */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "dgw.h"

#define RING_S   600		/* ends by itself after 10 minutes */
#define LATE_S   300		/* after a restart it still rings that late */
#define DIM      60		/* light of 255 while it snoozes */
#define SNOOZE   9		/* minutes from Home Assistant if none are set */

static volatile int phase = WAKE_REST;
static volatile uint32_t from;	/* only alarms from this time on */
static volatile int wish;
enum { WISH_NONE, WISH_RING, WISH_SNOOZE, WISH_END };

/* bit 0 = Sunday, 0 = only once */
static const struct { int days; const char *name; } sets[] = {
	{ 0, "Einmal" }, { 0x7f, "T\303\244glich" },
	{ 0x3e, "Montag bis Freitag" }, { 0x41, "Samstag und Sonntag" },
	{ -1, "Eigene Tage" }		/* any others, from the web page */
};

const char *wake_set_name(int i)
{
	return i < (int)(sizeof(sets) / sizeof(sets[0])) ? sets[i].name : NULL;
}

const char *wake_days(void)
{
	int i;

	for (i = 0; sets[i].days >= 0 && sets[i].days != cfg.wk_days; i++)
		;
	return sets[i].name;
}

int wake_tone(void)
{
	int no = siren_find(cfg.wk_tone);

	return no < 0 ? siren_find("clock") : no;	/* what siren_wake() does */
}

int wake_state(void)
{
	return phase;
}

/* the first alarm at or after t, 0 = none */
static uint32_t next(uint32_t t)
{
	struct clock c;
	int i;

	for (i = 0; i < 8; i++, t++) {
		t = clock_next(t, cfg.wk_time);
		if (!t || clock_local(t, &c) < 0)
			return 0;
		if (!cfg.wk_days || cfg.wk_days >> c.wday & 1)
			return t;
	}
	return 0;
}

uint32_t wake_next(void)
{
	uint32_t t = clock_now();

	return !t || !cfg.wk_on ? 0 : next(from > t ? from : t);
}

/* somebody has changed the settings: what is over does not ring any more */
void wake_changed(void)
{
	from = clock_now();
	cfg_wake_from(from);
	if (!cfg.wk_on)
		wish = WISH_END;
	ha_state_changed();
}

void wake_try(int on)
{
	wish = on ? WISH_RING : WISH_END;
}

/* one setting as text, -1 = that is not possible. "snooze_now" and "stop" are the
 * buttons in Home Assistant, they change nothing for the days to come. */
int wake_set(const char *key, const char *v)
{
	int n = atoi(v), i, h, m;

	if (!strcmp(key, "snooze_now")) {
		wish = WISH_SNOOZE;
		return 0;
	}
	if (!strcmp(key, "stop")) {
		wish = WISH_END;
		return 0;
	}
	if (!strcmp(key, "on")) {
		cfg.wk_on = !strcmp(v, "ON");
	} else if (!strcmp(key, "time")) {	/* hh:mm, maybe with seconds */
		h = n;
		v = strchr(v, ':');
		m = v ? atoi(v + 1) : -1;
		if (h < 0 || h > 23 || m < 0 || m > 59)
			return -1;
		cfg.wk_time = h * 60 + m;
	} else if (!strcmp(key, "days")) {
		for (i = 0; wake_set_name(i) && !english_is(v, sets[i].name); i++)
			;
		if (!wake_set_name(i) || sets[i].days < 0)
			return -1;
		cfg.wk_days = sets[i].days;
	} else if (!strcmp(key, "tone")) {
		i = siren_find(v);
		if (i < 0)
			return -1;
		strcpy(cfg.wk_tone, i < TONES ? siren_tones[i].key :
						own_tones[i - TONES].name);
	} else if (!strcmp(key, "volume")) {
		cfg.wk_vol = cfg_int(n, 0, 100);
	} else if (!strcmp(key, "light")) {
		cfg.wk_light = cfg_int(n, 0, WAKE_LIGHT);
	} else if (!strcmp(key, "snooze")) {
		cfg.wk_snooze = cfg_int(n, 0, WAKE_SNOOZE);
	} else {
		return -1;
	}
	cfg_wake();
	wake_changed();
	return 0;
}

static void show(int p, int light)
{
	led_wake(light);
	if (p == phase)
		return;
	phase = p;
	ha_state_changed();
}

static uint32_t since;		/* of this phase, ms */
static int rung;		/* the time it was set to, -1 = only a try */
static uint32_t due;		/* the same with the date */

static void ring(uint32_t now)
{
	wmprintf("[wecker] klingelt\r\n");
	siren_wake(cfg.wk_tone, RING_S, cfg.wk_vol);
	since = now;
	show(WAKE_RING, 255);
}

/* over until the next one */
static void end(void)
{
	uint32_t t = clock_now();

	wmprintf("[wecker] beendet\r\n");
	if (phase == WAKE_RING && siren_active())
		siren_stop();
	if (rung >= 0) {
		from = (t > due ? t : due) + 1;
		cfg_wake_from(from);
	}
	if (!cfg.wk_days && rung == cfg.wk_time) {	/* only once */
		cfg.wk_on = 0;
		cfg_wake();
	}
	show(WAKE_REST, 0);
}

static void snooze(uint32_t now)
{
	wmprintf("[wecker] schlummert\r\n");
	show(WAKE_SNOOZING, DIM);	/* before the tone ends */
	siren_stop();
	since = now;
}

/* The button goes down: the first time it snoozes, if that is switched on, then
 * it ends. 1 = the press was for the alarm clock. Light alone does not count,
 * or somebody would switch the alarm off without noticing. */
int wake_button(void)
{
	if (phase == WAKE_RING && cfg.wk_snooze) {
		snooze(os_ticks_to_msec(os_ticks_get()));
		return 1;
	}
	if (phase != WAKE_RING && phase != WAKE_SNOOZING)
		return 0;
	end();
	return 1;
}

static void rest(uint32_t now)
{
	uint32_t t = clock_now(), at = 0, lead = cfg.wk_light * 60, x;

	if (t && cfg.wk_on) {
		/* The clock was wrong and has been put right. While it gets
		 * light the next alarm may already be over, see end() */
		if (from > t + lead + LATE_S)
			from = t;
		at = next(from + LATE_S > t ? from : t - LATE_S);
	}
	rung = cfg.wk_time;
	due = at;
	if (!at) {
		show(WAKE_REST, 0);
	} else if (t >= at) {
		ring(now);
	} else if (at - t <= lead) {
		x = (lead - (at - t)) * 1000 / lead;	/* slow at first */
		show(WAKE_LIGHT_UP, 1 + x * x / 1000 * 254 / 1000);
	} else {
		show(WAKE_REST, 0);
	}
}

/* once per second */
void wake_step(uint32_t now)
{
	int w = wish;

	wish = WISH_NONE;
	if (phase == WAKE_RING || phase == WAKE_SNOOZING) {
		if (w == WISH_END) {
			end();
		} else if (phase == WAKE_SNOOZING) {
			if (now - since >= (cfg.wk_snooze ? cfg.wk_snooze :
							    SNOOZE) * 60000u)
				ring(now);
		} else if (w == WISH_SNOOZE) {
			snooze(now);
		} else if (now - since >= RING_S * 1000u) {
			end();
		} else if (now - since > 1500 && !siren_active() &&
			   audio_result() >= 0) {
			end();		/* the tone was stopped elsewhere */
		}		/* no sound at all: at least the light stays */
	} else if (w == WISH_END && phase == WAKE_LIGHT_UP && cfg.wk_on) {
		end();			/* already up, this one does not ring */
	} else if (w == WISH_RING) {
		rung = -1;
		ring(now);
	} else {
		rest(now);
	}
}

void wake_init(void)
{
	from = cfg.wk_from;
}
