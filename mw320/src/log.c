/* The last lines of the output, kept where they survive a restart and the change
 * to the other bank: retention RAM of the chip, only a power cut clears it. So
 * the page /log and tools/swd_diagnose.py can show why
 * this firmware gave up. */
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <wmstdio.h>
#include <wm_os.h>
#include "dgw.h"
#include "netz.h"

int serial_console_printf(char *str);
extern stdio_funcs_t serial_console_funcs;

/* only whole words, the retention RAM is no ordinary memory */
static void put(char c)
{
	uint32_t at, shift, w;

	if (LOG_KEEP->pos >= 2 * LOG_SIZE)
		LOG_KEEP->pos = LOG_SIZE;
	at = LOG_KEEP->pos % LOG_SIZE;
	shift = 8 * (at & 3);
	w = LOG_KEEP->text[at / 4];
	LOG_KEEP->text[at / 4] = (w & ~(0xffu << shift)) | (uint32_t)(uint8_t)c << shift;
	LOG_KEEP->pos++;
}

/* also from an interrupt or a crash */
void log_add(const char *s)
{
	static int in_line;
	uint32_t old = __get_PRIMASK(), t;
	char d[10];
	int n = 0;

	__disable_irq();
	for (; *s; s++) {
		if (*s == '\r')
			continue;
		if (!in_line && *s != '\n') {
			/* seconds since the start */
			t = xTaskGetTickCount() / configTICK_RATE_HZ;
			do
				d[n++] = '0' + t % 10;
			while ((t /= 10) && n < 10);
			while (n)
				put(d[--n]);
			put(' ');
			in_line = 1;
		}
		if (*s == '\n') {
			if (in_line)
				put('\n');
			in_line = 0;
		} else
			put(*s);
	}
	__set_PRIMASK(old);
}

/* wmstdio.c calls it with the finished text, one thread at a time */
static int print(char *s)
{
	log_add(s);
	return serial_console_printf(s);
}

void log_ready(void)
{
	if (LOG_KEEP->magic != LOG_MAGIC || LOG_KEEP->pos > 2 * LOG_SIZE) {
		LOG_KEEP->pos = 0;
		LOG_KEEP->magic = LOG_MAGIC;
	}
}

void log_start(void)
{
	serial_console_funcs.sf_printf = print;
}

/* output of the closed libraries: without name and password of the WLAN */
void wm_printf(const char *format, ...)
{
	static char s[160];
	va_list a;

	va_start(a, format);
	vsnprintf(s, sizeof(s), format, a);
	va_end(a);
	wlan_hide(s);
	wmprintf("%s", s);
}
