/* What lets the firmware run for years without anybody looking at it:
 * - the hardware watchdog restarts the chip when it hangs as a whole
 * - a thread that does not get on for minutes, or no WLAN for half an hour,
 *   leads to a restart as well
 * - a new address from the router is noticed
 * - without WLAN for 15 minutes the setup WLAN opens for 5 minutes, then the old
 *   WLAN gets its next chance, and so on. One radio cannot do both at once
 *   reliably, and like this it needs no memory while everything works.
 *
 * The SDK has something similar (healthmon), but that compares times in a way
 * that goes wrong when the clock of the system starts again after 49.7 days.
 */
#include <string.h>
#include <stdio.h>
#include <lwip/sockets.h>
#include "dgw.h"

#define STEP_MS   5000
#define STUCK_MS  (5 * 60 * 1000)
#define NO_WLAN_MS (30 * 60 * 1000)
#ifdef DGW_MINI
#define TO_SETUP_MS (3 * 60 * 1000)	/* somebody is waiting for it */
#else
#define TO_SETUP_MS (15 * 60 * 1000)	/* then the setup WLAN opens (setup.c) */
#endif

int wdt_drv_init(void);
mdev_t *wdt_drv_open(const char *name);
int wdt_drv_set_timeout(mdev_t *dev, uint32_t t);	/* 2^(16 + t) clocks */
int wdt_drv_start(mdev_t *dev);
int wdt_drv_strobe(mdev_t *dev);
unsigned long long xTaskGetTotalTickCount(void);
int wlan_get_current_rssi(short *rssi);

static volatile uint32_t seen[ALIVE_N];	/* 0 = does not run */
static volatile int link_up;
static int heap_low;
static mdev_t *wdt;

static uint32_t ms(void)
{
	return os_ticks_to_msec(os_ticks_get());
}

/* called by the threads all the time */
void alive(int who)
{
	seen[who] = ms() | 1;
}

void alive_wlan(int up)
{
	link_up = up;
}

/* the clock of the system starts again after 49.7 days, this one does not */
uint32_t uptime_s(void)
{
	return xTaskGetTotalTickCount() / 1000;
}

int heap_min(void)
{
	return heap_low;
}

/* While the flash is busy the clock of the system stands still for a while, so the thread
 * below may be late. Only for loops that end by themselves. */
void alive_feed(void)
{
	if (wdt)
		wdt_drv_strobe(wdt);
}

/* number of a thread that hangs, or -1. Signed, because a time may also be a
 * little newer than now. */
int alive_stuck(uint32_t now)
{
	int i;

	for (i = 0; i < ALIVE_N; i++)
		if (seen[i] && (int32_t)(now - seen[i]) > STUCK_MS)
			return i;
	return -1;
}

/* signal of the router in dBm, 0 = not known */
int wlan_rssi(void)
{
	short v = 0;

	if (!link_up || wlan_get_current_rssi(&v) != 0 || v >= 0 || v < -110)
		return 0;
	return v;
}

/* A new firmware without WLAN goes back to the old one first (main.c). The
 * initial version never does, there the setup WLAN is the only way. */
static int to_setup(void)
{
#ifdef DGW_MINI
	return 1;
#else
	return cfg.setup_auto && cfg.confirmed;
#endif
}

static void alive_main(os_thread_arg_t arg)
{
	uint32_t up_at = ms(), now;
	int why = -1, n;

	wdt_drv_init();
	wdt = wdt_drv_open("MDEV_WDT");
	if (wdt) {
		wdt_drv_set_timeout(wdt, 15);	/* the longest, about 40 s */
		wdt_drv_start(wdt);
		/* again, in case it did not take that without its clock */
		wdt_drv_set_timeout(wdt, 15);
	}
	while (why < 0) {
		if (wdt)
			wdt_drv_strobe(wdt);
		n = os_get_free_size();
		if (!heap_low || n < heap_low)
			heap_low = n;
		os_thread_sleep(os_msec_to_ticks(STEP_MS));
		now = ms();
		if (link_up) {
			up_at = now;
			wlan_check_ip();
		}
		why = alive_stuck(now);
		if (why < 0 && now - up_at > (to_setup() ? TO_SETUP_MS :
					      NO_WLAN_MS))
			why = ALIVE_N;
	}
	if (why == ALIVE_N && to_setup())
		setup_open();
	crash_note(why);
	wmprintf("[dgw] Ueberwachung: Neustart, Grund %d\r\n", why);
	pm_reboot_soc();
	while (1)	/* if that hangs too, the watchdog does it */
		os_thread_sleep(os_msec_to_ticks(1000));
}

void alive_start(void)
{
	static os_thread_t thread;
	static os_thread_stack_define(stack, 2048);	/* psm needs a lot */

	os_thread_create(&thread, "alive", alive_main, NULL, &stack, OS_PRIO_4);
}

/* Sends everything. Gives up when the other side takes nothing for ms_max, so a
 * phone that fell asleep cannot block a thread forever, or when it takes less
 * than 500 bytes a second altogether. -1 = failed */
int net_send(int fd, const void *b, int n, int ms_max)
{
	const uint8_t *p = b;
	uint32_t start = ms(), limit = ms_max + 2 * n;
	int waited = 0, r, err;
	socklen_t l;

	while (n > 0) {
		r = lwip_send(fd, p, n, MSG_DONTWAIT);
		if (r > 0) {
			p += r;
			n -= r;
			waited = 0;
			continue;
		}
		err = 0;
		l = sizeof(err);
		lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l);
		if ((err && err != EWOULDBLOCK && err != ENOMEM &&
		     err != EINPROGRESS) || waited >= ms_max ||
		    ms() - start > limit)
			return -1;
		os_thread_sleep(os_msec_to_ticks(10));
		waited += 10;
	}
	return 0;
}
