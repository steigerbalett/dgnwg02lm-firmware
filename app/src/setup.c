/* The setup WLAN:
 * - opens by itself for some minutes when the home WLAN is gone for long
 * - captive portal: a phone that joins shows the setup page without an address.
 *   The DHCP server names the gateway as DNS server, here every
 *   name gets the address of the gateway, and web.c answers every address with
 *   the setup page.
 */
#include <string.h>
#include <lwip/sockets.h>
#include "dgw.h"

#define SETUP_MS  (5 * 60 * 1000)	/* open for this time, */
#define USED_MS   (10 * 60 * 1000)	/* longer while somebody uses it */

static volatile uint32_t used_at;	/* 0 = nobody there yet */
static int limited;			/* 1 = ends by itself */

int is_uap_started(void);	/* SDK */

static uint32_t ms(void)
{
	return os_ticks_to_msec(os_ticks_get());
}

/* The SDK starts its setup WLAN when "configured" is 0. The data of the old
 * WLAN stays stored. setup_tmp is written first and removed last, so a power
 * cut at any moment cannot leave the gateway in the setup mode for good. */
void setup_open(void)
{
	psm_set_single("dgw", "setup_tmp", "1");
	psm_set_single("network", "configured", "0");
}

void setup_done(void)
{
	psm_set_single("network", "configured", "1");
	psm_set_single("dgw", "setup_tmp", "0");
}

int setup_state(void)
{
	char c[8] = "", t[8] = "";

	psm_get_single("network", "configured", c, sizeof(c));
	psm_get_single("dgw", "setup_tmp", t, sizeof(t));
	if (c[0] != '1')
		return t[0] == '1' ? SETUP_SHORT : SETUP_STAY;
	if (t[0] == '1')
		psm_set_single("dgw", "setup_tmp", "0");
	return SETUP_NO;
}

void setup_used(void)
{
	used_at = ms() | 1;
}

/* Makes the answer out of a DNS question of n bytes, room for 16 more.
 * Returns its length, 0 = no answer. */
static int dns_answer(uint8_t *b, int n)
{
	static const uint8_t a[16] = {
		0xc0, 12, 0, 1, 0, 1,	/* the name above, type A, internet */
		0, 0, 0, 5, 0, 4,	/* valid for 5 s, 4 bytes */
		192, 168, 10, 1 };	/* fixed in the SDK */
	int p = 12, is_a;

	/* a normal question (not an answer), exactly one */
	if (n < 17 || (b[2] & 0xf8) || b[4] || b[5] != 1)
		return 0;
	while (p < n && b[p]) {
		if (b[p] > 63)
			return 0;
		p += b[p] + 1;
	}
	if (p + 5 > n)
		return 0;
	is_a = !b[p + 1] && b[p + 2] == 1;
	p += 5;
	b[2] = 0x84 | (b[2] & 1);	/* answer, sure */
	b[3] = 0x80;
	memset(b + 6, 0, 6);
	if (is_a) {
		b[7] = 1;
		memcpy(b + p, a, sizeof(a));
		p += sizeof(a);
	}
	return p;		/* no address for IPv6 and the others */
}

static void setup_main(os_thread_arg_t arg)
{
	static uint8_t b[320];
	uint32_t from = ms(), now;
	struct sockaddr_in sa;
	socklen_t sl;
	int s = -1, n;

	do {
		if (s < 0) {
			/* the network starts together with the WLAN */
			os_thread_sleep(os_msec_to_ticks(1000));
			now = ms();
			if (!is_uap_started())
				continue;
			s = lwip_socket(AF_INET, SOCK_DGRAM, 0);
			memset(&sa, 0, sizeof(sa));
			sa.sin_family = AF_INET;
			sa.sin_port = htons(53);
			if (s >= 0 && lwip_bind(s, (struct sockaddr *)&sa,
						sizeof(sa)) < 0) {
				lwip_close(s);
				s = -1;
			}
		} else {
			struct timeval tv = { 1, 0 };
			fd_set f;

			FD_ZERO(&f);
			FD_SET(s, &f);
			n = lwip_select(s + 1, &f, NULL, NULL, &tv);
			if (n < 0)
				os_thread_sleep(os_msec_to_ticks(1000));
			sl = sizeof(sa);
			if (n > 0 && (n = lwip_recvfrom(s, b, sizeof(b) - 16, 0,
					(struct sockaddr *)&sa, &sl)) > 0 &&
			    (n = dns_answer(b, n)) > 0)
				lwip_sendto(s, b, n, 0, (struct sockaddr *)&sa,
					    sl);
		}
		now = ms();
	} while (!limited || now - from < SETUP_MS ||
		 (used_at && (int32_t)(now - used_at) < USED_MS));
	wmprintf("[dgw] Setup-WLAN beendet\r\n");
	setup_done();
	restart_note(WHY_SETUP_END);
	reboot_later(500);
	os_thread_self_complete(NULL);
}

void setup_start(int ends)
{
	static os_thread_t thread;
	static os_thread_stack_define(stack, 2048);	/* psm needs a lot */

	limited = ends;
	os_thread_create(&thread, "setup", setup_main, NULL, &stack, OS_PRIO_3);
}

