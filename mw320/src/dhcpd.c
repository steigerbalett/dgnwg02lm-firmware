/* DHCP server for the setup WLAN: hands out 192.168.10.2 to .9 and names the
 * gateway as router and DNS server (setup.c answers there). */
#include <string.h>
#include <lwip/udp.h>
#include <lwip/ip.h>
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "netz.h"

#define NET 192, 168, 10
#define FIRST 2
#define PLACES 8
#define LEASE 0, 0, 14, 16	/* one hour */

enum { DISCOVER = 1, OFFER, REQUEST, DECLINE, ACK, NAK, RELEASE, INFORM };

static uint8_t macs[PLACES][6];
static uint32_t used[PLACES], turn;	/* the oldest place is given away again */

static const uint8_t cookie[4] = { 99, 130, 83, 99 };

static int place(const uint8_t *mac)
{
	int i, best = 0;

	for (i = 0; i < PLACES; i++)
		if (used[i] && !memcmp(macs[i], mac, 6)) {
			used[i] = ++turn;
			return i;
		}
	for (i = 1; i < PLACES; i++)
		if (used[i] < used[best])
			best = i;
	memcpy(macs[best], mac, 6);
	used[best] = ++turn;
	return best;
}

static const uint8_t *option(const uint8_t *in, int len, int code, int want)
{
	int p = 240;

	while (p < len && in[p] != 255) {
		if (!in[p]) {
			p++;
			continue;
		}
		if (p + 1 >= len || p + 2 + in[p + 1] > len)
			return NULL;
		if (in[p] == code)
			return in[p + 1] == want ? in + p + 2 : NULL;
		p += 2 + in[p + 1];
	}
	return NULL;
}

/* out needs DHCPD_MAX bytes */
int dhcpd_answer(const uint8_t *in, int len, uint8_t *out)
{
	static const uint8_t opts[] = {
		54, 4, NET, 1,			/* server */
		51, 4, LEASE,
		1, 4, 255, 255, 255, 0,
		3, 4, NET, 1,			/* router */
		6, 4, NET, 1,			/* DNS */
		255 };
	const uint8_t me[4] = { NET, 1 };
	const uint8_t *t, *want, *server;
	uint8_t ip[4] = { NET, 0 };
	int type, p;

	if (len < 244 || in[0] != 1 || in[1] != 1 || in[2] != 6 ||
	    memcmp(in + 236, cookie, 4))
		return 0;
	t = option(in, len, 53, 1);
	if (!t || (*t != DISCOVER && *t != REQUEST))
		return 0;
	server = option(in, len, 54, 4);
	if (server && memcmp(server, me, 4))
		return 0;		/* means another server */
	ip[3] = FIRST + place(in + 28);
	type = *t == DISCOVER ? OFFER : ACK;
	if (type == ACK) {
		want = option(in, len, 50, 4);
		if (!want)
			want = in + 12;	/* renews its address */
		if (memcmp(want, ip, 4))
			type = NAK;
	}
	memset(out, 0, DHCPD_MAX);
	memcpy(out, in, 12);		/* id and flags */
	out[0] = 2;
	out[3] = 0;
	memset(out + 8, 0, 2);
	if (type != NAK)
		memcpy(out + 16, ip, 4);
	memcpy(out + 20, me, 4);
	memcpy(out + 28, in + 28, 16);
	memcpy(out + 236, cookie, 4);
	p = 240;
	out[p++] = 53;
	out[p++] = 1;
	out[p++] = type;
	if (type == NAK) {
		memcpy(out + p, opts, 6);
		p += 6;
		out[p++] = 255;
	} else {
		memcpy(out + p, opts, sizeof(opts));
		p += sizeof(opts);
	}
	return DHCPD_MAX;		/* some clients want at least 300 bytes */
}

static void question(void *arg, struct udp_pcb *pcb, struct pbuf *q,
		     const ip_addr_t *from, u16_t port)
{
	static uint8_t in[600];
	struct pbuf *a;
	int n = 0;

	if (ip_current_input_netif() == netz_uap())
		n = pbuf_copy_partial(q, in, sizeof(in), 0);
	pbuf_free(q);
	if (!n || !(a = pbuf_alloc(PBUF_TRANSPORT, DHCPD_MAX, PBUF_RAM)))
		return;
	if (dhcpd_answer(in, n, a->payload))
		udp_sendto_if(pcb, a, IP_ADDR_BROADCAST, 68, netz_uap());
	pbuf_free(a);
}

static void start(void *arg)
{
	static struct udp_pcb *pcb;

	if (pcb || !(pcb = udp_new()))
		return;
	ip_set_option(pcb, SOF_BROADCAST);
	ip_set_option(pcb, SOF_REUSEADDR);
	if (udp_bind(pcb, IP_ADDR_ANY, 67) != ERR_OK) {
		udp_remove(pcb);
		pcb = NULL;
		return;
	}
	udp_recv(pcb, question, NULL);
}

void dhcpd_start(void)
{
	tcpip_callback(start, NULL);
}
