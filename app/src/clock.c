/* Date and time, for the alarm clock of 0.9.0. Home Assistant tells the time and the rule
 * for summer time, as text like "CET-1CEST,M3.5.0,M10.5.0/3" (POSIX). In between the
 * gateway counts on by itself. */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "dgw.h"

#define DAY 86400

struct rule {
	int month, week, wday, time;	/* time in seconds, may be negative */
};
static struct zone {
	int std, dst;		/* seconds east of Greenwich */
	int has_dst;
	struct rule from, to;
} zone;
static uint32_t base;		/* time at the start of the gateway, 0 = not known */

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

/* tz NULL or damaged = stays */
void clock_set(uint32_t now, const char *tz)
{
	struct zone z;

	if (now < start_2020())
		return;
	if (!base)
		wmprintf("[uhr] Uhrzeit ist da\r\n");
	base = now - uptime_s();
	if (tz && strlen(tz) < CFG_STR && strcmp(tz, cfg.tz) && !parse(tz, &z)) {
		zone = z;
		strcpy(cfg.tz, tz);
		psm_set_single("dgw", "tz", tz);
	}
}

/* the time zone from the last start */
void clock_init(void)
{
	struct zone z;

	if (!parse(cfg.tz, &z))
		zone = z;
}

uint32_t clock_now(void)
{
	return base ? base + uptime_s() : 0;
}

/* -1 = the time is not known */
int clock_local(uint32_t t, struct clock *c)
{
	int32_t s = t - start_2020(), from, to;
	int off = zone.std, n, on;

	if (t < start_2020())
		return -1;
	if (zone.has_dst) {
		date((s + zone.std) / DAY + days(2020, 1, 1), c);
		from = when(c->year, &zone.from) - zone.std;
		to = when(c->year, &zone.to) - zone.dst;
		on = from < to ? s >= from && s < to : s >= from || s < to;
		if (on)
			off = zone.dst;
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
