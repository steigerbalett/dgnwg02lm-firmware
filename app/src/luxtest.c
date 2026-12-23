/* Series of measurements for the light sensor, until its curve is known. The web page saves them
 * together with the value of a lux meter, so that a later version can know the curve of the
 * sensor. Measures with all three gains of the ADC and over whole periods of a flickering
 * lamp (100 Hz). To remove it: this file, luxtest_* in sensor.c, web.c and dgw.h, and the
 * section "luxs" of the web page. */
#include <string.h>
#include <stdio.h>
#include "dgw.h"

#define DARK_MS 400		/* the ring goes out and the sensor settles */
#define TIME_MS 200

static struct {
	int n, min, max;
	int32_t sum;
} m[3];
static volatile int wanted, ready;

int luxtest_wanted(void)
{
	return wanted;
}

static void measure(int gain)
{
	uint32_t t;
	int v;

	memset(&m[gain], 0, sizeof(m[gain]));
	t = os_ticks_to_msec(os_ticks_get());
	do {
		v = lux_sample();
		if (!m[gain].n || v < m[gain].min)
			m[gain].min = v;
		if (!m[gain].n || v > m[gain].max)
			m[gain].max = v;
		m[gain].sum += v;
		m[gain].n++;
		os_thread_sleep(os_msec_to_ticks(1));
	} while (os_ticks_to_msec(os_ticks_get()) - t < TIME_MS);
}

/* in the thread of the sensor, nobody else uses the ADC */
void luxtest_run(void)
{
	int gain, ok = 1;

	led_pause(1);
	os_thread_sleep(os_msec_to_ticks(DARK_MS));
	for (gain = 0; gain < 3 && ok; gain++) {	/* 0.5, 1 and 2 */
		ok = lux_gain(gain) == 0;
		if (ok)
			measure(gain);
	}
	led_pause(0);
	ready = ok ? 1 : -1;
	wanted = 0;
}

/* measures now, takes about a second. -1 = does not work */
int luxtest_json(char *out, int size)
{
	int i, n = 0;

	ready = 0;
	wanted = 1;
	for (i = 0; i < 100 && !ready; i++)
		os_thread_sleep(os_msec_to_ticks(50));
	wanted = 0;
	if (ready != 1)
		return -1;
	n = snprintf(out, size, "{\"ok\":1,\"msg\":\"Gemessen\",\"gain\":[");
	for (i = 0; i < 3; i++) {
		int avg = m[i].sum * 10 / m[i].n;	/* tenths */

		n += snprintf(out + n, size - n, "%s{\"avg10\":%d,\"min\":%d,"
			      "\"max\":%d,\"n\":%d}", i ? "," : "", avg,
			      m[i].min, m[i].max, m[i].n);
	}
	return n + snprintf(out + n, size - n, "]}");
}
