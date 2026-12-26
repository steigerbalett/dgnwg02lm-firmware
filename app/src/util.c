/* Small helpers: CRC, tiny JSON/form parsing, delayed reboot */
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "dgw.h"

char dev_id[8] = "000000";
char dev_ip[16] = "";

/* CRC used by the Marvell image format: reflected CRC-32 (0xEDB88320),
 * init and final XOR 0. */
static uint32_t crc_tab[256];
static int crc_ready;

uint32_t crc32_mrvl(const void *data, uint32_t len, uint32_t crc)
{
	const uint8_t *p = data;
	uint32_t i, k, c;

	if (!crc_ready) {
		for (i = 0; i < 256; i++) {
			c = i;
			for (k = 0; k < 8; k++)
				c = (c >> 1) ^ ((c & 1) ? 0xEDB88320 : 0);
			crc_tab[i] = c;
		}
		crc_ready = 1;
	}
	while (len--)
		crc = crc_tab[(crc ^ *p++) & 0xff] ^ (crc >> 8);
	return crc;
}

/* find "key" followed by ':' at any depth, returns pointer to the value */
static const char *json_find(const char *js, const char *key)
{
	int kl = strlen(key);
	const char *p = js;

	while ((p = strchr(p, '"')) != NULL) {
		p++;
		if (!strncmp(p, key, kl) && p[kl] == '"') {
			const char *q = p + kl + 1;
			while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
				q++;
			if (*q == ':') {
				q++;
				while (*q == ' ' || *q == '\t' || *q == '\r' ||
				       *q == '\n')
					q++;
				return q;
			}
		}
		/* skip to end of this string */
		while (*p && *p != '"') {
			if (*p == '\\' && p[1])
				p++;
			p++;
		}
		if (*p)
			p++;
	}
	return NULL;
}

int json_get_str(const char *js, const char *key, char *out, int outlen)
{
	const char *v = json_find(js, key);
	int n = 0;

	if (!v || *v != '"')
		return -1;
	v++;
	while (*v && *v != '"' && n < outlen - 1) {
		if (*v == '\\' && v[1])
			v++;
		out[n++] = *v++;
	}
	out[n] = 0;
	return n;
}

int json_get_int(const char *js, const char *key, int *out)
{
	const char *v = json_find(js, key);

	if (!v)
		return -1;
	if (*v == '"')
		v++;
	if (!(*v == '-' || (*v >= '0' && *v <= '9')))
		return -1;
	/* accept decimals like 0.8 by scaling later in the caller */
	*out = atoi(v);
	return 0;
}

const char *json_get_obj(const char *js, const char *key)
{
	const char *v = json_find(js, key);

	if (!v || *v != '{')
		return NULL;
	return v;
}

static int hexval(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* application/x-www-form-urlencoded: key=value&key2=value2
 * 0 = found, -1 = not there, -2 = longer than out or with control characters.
 * out is empty then: a value that was cut would lock its user out. */
int form_get(const char *body, const char *key, char *out, int outlen)
{
	int kl = strlen(key), n = 0, c, h, l;
	const char *p = body;

	out[0] = 0;
	while (strncmp(p, key, kl) || p[kl] != '=') {
		p = strchr(p, '&');
		if (!p)
			return -1;
		p++;
	}
	for (p += kl + 1; *p && *p != '&'; p++) {
		c = (uint8_t)*p;
		if (c == '+') {
			c = ' ';
		} else if (c == '%' && (h = hexval(p[1])) >= 0 &&
			   (l = hexval(p[2])) >= 0) {
			c = h * 16 + l;
			p += 2;
		}
		if (n >= outlen - 1 || c < 0x20 || c == 0x7f) {
			out[0] = 0;
			return -2;
		}
		out[n++] = (char)c;
	}
	out[n] = 0;
	return 0;
}

/* for a name that goes into JSON texts: valid UTF-8 without control characters,
 * quotation marks and backslashes */
int text_ok(const char *s)
{
	int more = 0;

	if (!*s || *s == ' ')
		return 0;
	for (; *s; s++) {
		unsigned char c = *s;

		if (more) {
			if ((c & 0xc0) != 0x80)
				return 0;
			more--;
		} else if (c < 0x20 || c == 0x7f || c == '"' || c == '\\') {
			return 0;
		} else if (c >= 0x80) {
			if (c >= 0xc2 && c <= 0xdf)
				more = 1;
			else if ((c & 0xf0) == 0xe0)
				more = 2;
			else if (c >= 0xf0 && c <= 0xf4)
				more = 3;
			else
				return 0;
		}
	}
	return more == 0;
}

/* Is the version a newer than b? "0.10.1" is newer than "0.9.0", and "0.9.0"
 * than "0.9.0-test5". */
int ver_newer(const char *a, const char *b)
{
	int x, y;

	while (*a || *b) {
		for (x = 0; *a >= '0' && *a <= '9'; a++)
			x = x % 100000 * 10 + *a - '0';
		for (y = 0; *b >= '0' && *b <= '9'; b++)
			y = y % 100000 * 10 + *b - '0';
		if (x != y)
			return x > y;
		if ((!*a && *b == '-') || (*a == '-' && !*b))
			return !*a;
		a += *a != 0;
		b += *b != 0;
	}
	return 0;
}

static os_thread_t reboot_thread;
static os_thread_stack_define(reboot_stack, 1024);
static int reboot_ms;
volatile int rebooting;		/* api.c says goodbye then */
volatile int reboot_hold;

static void reboot_main(os_thread_arg_t arg)
{
	int i;

	os_thread_sleep(os_msec_to_ticks(reboot_ms));
	for (i = 0; reboot_hold && i < 600; i++)	/* 5 min at most */
		os_thread_sleep(os_msec_to_ticks(500));
	wmprintf("[dgw] reboot\r\n");
	pm_reboot_soc();
	while (1)
		os_thread_sleep(os_msec_to_ticks(1000));
}

void reboot_later(int ms)
{
	static int started;

	if (started)
		return;
	started = 1;
	rebooting = 1;
	reboot_ms = ms;
	os_thread_create(&reboot_thread, "reboot", reboot_main, NULL,
			 &reboot_stack, OS_PRIO_1);
}
