/* Date and time, for the alarm clock. Home Assistant tells the time and the rule
 * for summer time, as text like "CET-1CEST,M3.5.0,M10.5.0/3" (POSIX). In between the
 * gateway counts on by itself. With MQTT, or while Home Assistant does not answer, a
 * time server is asked. */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "dgw.h"

#define DAY 86400
#define HA_WAIT 120		/* so long Home Assistant has time to tell it */

struct rule {
	int month, week, wday, time;	/* time in seconds, may be negative */
};
static struct zone {
	int std, dst;		/* seconds east of Greenwich */
	int has_dst;
	struct rule from, to;
} zones[2];
static volatile int cur;	/* this one counts, the other one may be filled */
static volatile uint32_t base;	/* time at the start of the gateway, 0 = not known */

/* ---- calendar: days since 1970-01-01 ---- */

static int days(int y, int m, int d)
{
	y -= m <= 2;
	m += m > 2 ? -3 : 9;		/* March is month 0 */
	return y * 365 + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + d - 719469;
}

static void date(int n, struct clock *c)
{
	int y, m, d;

	n += 719468;			/* since 0000-03-01 */
	y = n / 365;
	while (y * 365 + y / 4 - y / 100 + y / 400 > n)
		y--;
	d = n - (y * 365 + y / 4 - y / 100 + y / 400);
	m = (5 * d + 2) / 153;
	c->day = d - (153 * m + 2) / 5 + 1;
	c->month = m < 10 ? m + 3 : m - 9;
	c->year = y + (m >= 10);
}

static int weekday(int n)	/* 0 = Sunday */
{
	return (n + 4) % 7;
}

/* ---- time zone ---- */

static const char *number(const char *s, int *v)
{
	char *e;

	*v = strtol(s, &e, 10);
	return e;
}

/* [+-]hh[:mm[:ss]] in seconds, NULL = damaged */
static const char *hms(const char *s, int *sec)
{
	int neg = *s == '-', v, i, sum = 0;
	static const int unit[3] = { 3600, 60, 1 };

	if (*s == '-' || *s == '+')
		s++;
	for (i = 0; i < 3; i++) {
		if (*s < '0' || *s > '9')
			return NULL;
		s = number(s, &v);
		if (v > (i ? 59 : 167))
			return NULL;
		sum += v * unit[i];
		if (*s != ':')
			break;
		s++;
	}
	*sec = neg ? -sum : sum;
	return s;
}

static const char *name(const char *s)
{
	const char *b = s;

	if (*s == '<') {
		while (*s && *s != '>')
			s++;
		return *s ? s + 1 : NULL;
	}
	while ((*s | 32) >= 'a' && (*s | 32) <= 'z')
		s++;
	return s - b >= 3 ? s : NULL;
}

/* ,Mmonth.week.day[/time] */
static const char *rule(const char *s, struct rule *r)
{
	if (s[0] != ',' || s[1] != 'M')
		return NULL;
	s = number(s + 2, &r->month);
	if (*s != '.')
		return NULL;
	s = number(s + 1, &r->week);
	if (*s != '.')
		return NULL;
	s = number(s + 1, &r->wday);
	r->time = 2 * 3600;
	if (*s == '/')
		s = hms(s + 1, &r->time);
	return r->month >= 1 && r->month <= 12 && r->week >= 1 && r->week <= 5 &&
	       r->wday >= 0 && r->wday <= 6 ? s : NULL;
}

static int parse(const char *s, struct zone *z)
{
	memset(z, 0, sizeof(*z));
	s = name(s);
	if (!s || !(s = hms(s, &z->std)))
		return -1;
	z->std = -z->std;		/* there west is positive */
	if (!*s)
		return 0;
	s = name(s);
	if (!s)
		return -1;
	z->dst = -z->std - 3600;
	if (*s && *s != ',' && !(s = hms(s, &z->dst)))
		return -1;
	z->dst = -z->dst;
	s = rule(s, &z->from);
	if (s)
		s = rule(s, &z->to);
	if (!s || *s)
		return -1;
	z->has_dst = 1;
	return 0;
}

/* seconds since 1970, by the clock on the wall */
static int32_t when(int year, const struct rule *r)
{
	int first = days(year, r->month, 1), d;
	int next = r->month == 12 ? days(year + 1, 1, 1) : days(year, r->month + 1, 1);

	d = first + (r->wday - weekday(first) + 7) % 7 + 7 * (r->week - 1);
	while (d >= next)
		d -= 7;
	return (d - days(2020, 1, 1)) * DAY + r->time;
}

/* ---- for the others ---- */

static uint32_t start_2020(void)	/* so that 32 bits with a sign are enough */
{
	return (uint32_t)days(2020, 1, 1) * DAY;
}

/* takes over a time zone, "" = the usual one; damaged = the old one stays */
static int take(const char *tz)
{
	int other = !cur;

	if (parse(tz[0] ? tz : CLOCK_ZONE, &zones[other]) < 0)
		return -1;
	cur = other;
	return 0;
}

int clock_zone(const char *tz)
{
	if (strlen(tz) >= CFG_STR || take(tz) < 0)
		return -1;
	if (strcmp(tz, cfg.tz)) {
		strcpy(cfg.tz, tz);
		psm_set_single("dgw", "tz", tz);
	}
	return 0;
}

/* tz NULL, "" or damaged = stays */
void clock_set(uint32_t now, const char *tz)
{
	if (now < start_2020())
		return;
	if (!base)
		wmprintf("[uhr] Uhrzeit ist da\r\n");
	base = now - uptime_s();
	if (tz && tz[0] && strcmp(tz, cfg.tz))
		clock_zone(tz);
}

/* the time zone from the last start */
void clock_init(void)
{
	if (take(cfg.tz) < 0)
		take("");
}

static int asked;

void clock_server(void)
{
	if (asked)
		netz_time(cfg.ntp[0] ? cfg.ntp : CLOCK_SERVER);
}

/* once per second: who tells the time? */
void clock_step(void)
{
	if (asked || base || !dev_ip[0] ||
	    uptime_s() < (cfg.ha_direct ? HA_WAIT : 1))
		return;
	asked = 1;
	clock_server();
}

uint32_t clock_now(void)
{
	return base ? base + uptime_s() : 0;
}

/* -1 = the time is not known */
int clock_local(uint32_t t, struct clock *c)
{
	int32_t s = t - start_2020(), from, to;
	const struct zone *z = &zones[cur];
	int off = z->std, n, on;

	if (t < start_2020())
		return -1;
	if (z->has_dst) {
		date((s + z->std) / DAY + days(2020, 1, 1), c);
		from = when(c->year, &z->from) - z->std;
		to = when(c->year, &z->to) - z->dst;
		on = from < to ? s >= from && s < to : s >= from || s < to;
		if (on)
			off = z->dst;
	}
	s += off;
	if (s < 0)
		s = 0;
	n = s / DAY + days(2020, 1, 1);
	date(n, c);
	c->wday = weekday(n);
	s %= DAY;
	c->hour = s / 3600;
	c->min = s / 60 % 60;
	c->sec = s % 60;
	return 0;
}

/* seconds from what the clock shows at t to this minute, -12 h..12 h */
static int off_by(uint32_t t, int minute)
{
	struct clock c;
	int d;

	clock_local(t, &c);
	d = minute * 60 - (c.hour * 3600 + c.min * 60 + c.sec);
	return d > DAY / 2 ? d - DAY : d < -DAY / 2 ? d + DAY : d;
}

/* The first time at or after t at which the clock shows this minute of the day,
 * 0 = the time is not known. When summer time begins it may be left out, then it
 * is the moment of the change. When it ends, only the first of two counts. */
uint32_t clock_next(uint32_t t, int minute)
{
	uint32_t n, lo, mid;
	int d;

	if (t < start_2020())
		return 0;
	d = off_by(t, minute);
	n = t + (d < 0 ? d + DAY : d);
	d = off_by(n, minute);	/* the time was changed in between */
	if (d && !off_by(n + d, minute)) {
		n += d;
	} else if (d < 0) {
		for (lo = n + d; n - lo > 1; ) {
			mid = lo + (n - lo) / 2;
			if (off_by(mid, minute) > 0)
				lo = mid;
			else
				n = mid;
		}
	}
	return off_by(n - 3600, minute) ? n : clock_next(n + 1, minute);
}
