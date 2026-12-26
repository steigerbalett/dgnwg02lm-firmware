/* mDNS responder: announces the gateway as <host name>.local and dgw-<id>.local with the service
 * _esphomelib._tcp, so that Home Assistant finds it by itself.
 *
 * Every question about one of our names gets all records as the answer. The
 * names in it are not compressed, only the ones in questions may be.
 */
#include <string.h>
#include <stdio.h>
#include <lwip/sockets.h>
#include "dgw.h"
#include "noise.h"

#define GROUP 0xE00000FB	/* 224.0.0.251 */
#define PORT 5353
#define ANNOUNCE_MS 120000	/* also without a question, in case the
				 * router does not forward multicast */
#define SERVICE "_esphomelib._tcp.local"

int wifi_set_mac_multicast_addr(const char *list, uint32_t n);

enum { T_A = 1, T_PTR = 12, T_TXT = 16, T_SRV = 33, T_ANY = 255 };

static uint8_t out[800], in[1024];
static int n;
static char host[CFG_HOST + 6], old[24], inst[48];
static volatile int again;	/* announce again */
static volatile int fresh;	/* new connection: join and announce again */

static void u16(int v)
{
	out[n++] = v >> 8;
	out[n++] = v;
}

/* "a.b.local" as labels */
static void name(const char *s)
{
	while (*s) {
		const char *d = strchr(s, '.');
		int l = d ? d - s : (int)strlen(s);

		out[n++] = l;
		memcpy(out + n, s, l);
		n += l;
		s += l + (d != NULL);
	}
	out[n++] = 0;
}

/* start of a record, returns where its length goes. flush = only we have it */
static int rec(const char *who, int type, int flush, int ttl)
{
	name(who);
	u16(type);
	u16(flush ? 0x8001 : 1);
	u16(0);
	u16(ttl);
	u16(0);
	return n - 2;
}

static void rec_end(int at)
{
	out[at] = (n - at - 2) >> 8;
	out[at + 1] = n - at - 2;
}

static void txt(const char *s)
{
	int l = strlen(s);

	out[n++] = l;
	memcpy(out + n, s, l);
	n += l;
}

/* all records. q = the question for a client that is no real mDNS one */
static void build(int id, const uint8_t *q, int qlen, uint32_t ip)
{
	uint8_t mac[6] = { 0 };
	char b[60];
	int at;

	n = 0;
	u16(id);
	u16(0x8400);		/* answer, authoritative */
	u16(q ? 1 : 0);
	u16(5);
	u16(0);
	u16(0);
	if (q) {
		memcpy(out + n, q, qlen);
		n += qlen;
	}
	at = rec(SERVICE, T_PTR, 0, 4500);
	name(inst);
	rec_end(at);
	at = rec(inst, T_SRV, 1, 120);
	u16(0);
	u16(0);
	u16(6053);
	name(host);
	rec_end(at);
	at = rec(inst, T_TXT, 1, 4500);
	wlan_get_mac_address(mac);
	snprintf(b, sizeof(b), "mac=%02x%02x%02x%02x%02x%02x", mac[0], mac[1],
		 mac[2], mac[3], mac[4], mac[5]);
	txt(b);
	snprintf(b, sizeof(b), "friendly_name=%s", dev_name());
	txt(b);
	txt("version=" DGW_VERSION);
	txt("board=dgnwg02lm");
	txt("network=wifi");
	if (cfg.api_key_set) {
		txt("api_encryption=" NOISE_NAME);
	} else {
		txt("api_encryption_supported=" NOISE_NAME);
		txt("api_provisioning=zero-psk");
	}
	rec_end(at);
	at = rec(host, T_A, 1, 120);
	memcpy(out + n, &ip, 4);
	n += 4;
	rec_end(at);
	at = rec(old, T_A, 1, 120);	/* the name of older versions */
	memcpy(out + n, &ip, 4);
	n += 4;
	rec_end(at);
}

/* reads a name at pos into o, returns the position after it or -1 */
static int get_name(const uint8_t *b, int len, int pos, char *o, int ol)
{
	int end = -1, k = 0, hops = 0;

	while (pos < len) {
		int l = b[pos];

		if (l == 0) {
			o[k] = 0;
			return end < 0 ? pos + 1 : end;
		}
		if (l >= 0xc0) {
			if (pos + 1 >= len || ++hops > 10)
				return -1;
			if (end < 0)
				end = pos + 2;
			pos = (l & 0x3f) << 8 | b[pos + 1];
			continue;
		}
		if (l > 63 || pos + 1 + l > len || k + l + 2 > ol)
			return -1;
		if (k)
			o[k++] = '.';
		for (pos++; l--; pos++)	/* names ignore upper and lower case */
			o[k++] = b[pos] >= 'A' && b[pos] <= 'Z' ? b[pos] | 32 :
								  b[pos];
	}
	return -1;
}

/* 1 = one of the questions is for us, *qlen = length of the first one */
static int asked(const uint8_t *b, int len, int *qlen)
{
	static char s[256];
	int cnt, pos = 12, i, hit = 0, type;

	if (len < 12 || (b[2] & 0xf8))	/* an answer, or not a question */
		return 0;
	cnt = b[4] << 8 | b[5];
	for (i = 0; i < cnt; i++) {
		pos = get_name(b, len, pos, s, sizeof(s));
		if (pos < 0 || pos + 4 > len)
			break;
		type = b[pos] << 8 | b[pos + 1];
		pos += 4;
		if (i == 0)
			*qlen = pos - 12;
		if (!strcmp(s, SERVICE))
			hit |= type == T_PTR || type == T_ANY;
		else if (!strcmp(s, inst))
			hit |= type == T_SRV || type == T_TXT || type == T_ANY;
		else if (!strcmp(s, host) || !strcmp(s, old))
			hit |= type == T_A || type == T_ANY;
	}
	return hit;
}

static uint32_t own_ip(void)
{
	struct in_addr a = { 0 };

	inet_aton(dev_ip, &a);
	return a.s_addr;
}

static int join(void)
{
	static uint8_t mac[6] = { 0x01, 0x00, 0x5e, 0x00, 0x00, 0xfb };
	struct sockaddr_in sa;
	struct ip_mreq mr;
	int s = lwip_socket(AF_INET, SOCK_DGRAM, 0), one = 1;
	uint8_t ttl = 255;

	if (s < 0)
		return -1;
	lwip_setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(PORT);
	sa.sin_addr.s_addr = htonl(INADDR_ANY);
	if (lwip_bind(s, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
		lwip_close(s);
		return -1;
	}
	lwip_setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
	mr.imr_multiaddr.s_addr = htonl(GROUP);
	mr.imr_interface.s_addr = own_ip();
	if (lwip_setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mr,
			    sizeof(mr)) < 0)
		wmprintf("[mdns] keine Multicast-Gruppe\r\n");
	/* Directly to the chip, again after every connect. Not with
	 * wifi_remove_mcast_filter(): it crashes with an empty list, and also
	 * when it takes the last entry out. */
	wifi_set_mac_multicast_addr((const char *)mac, 1);
	return s;
}

static void announce(int s)
{
	struct sockaddr_in to;

	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(PORT);
	to.sin_addr.s_addr = htonl(GROUP);
	build(0, NULL, 0, own_ip());
	lwip_sendto(s, out, n, 0, (struct sockaddr *)&to, sizeof(to));
}

static void mdns_main(os_thread_arg_t arg)
{
	int s = -1, burst = 0;
	uint32_t last = 0;

	while (1) {
		struct timeval tv = { 1, 0 };
		uint32_t now = os_ticks_to_msec(os_ticks_get());
		struct sockaddr_in from;
		socklen_t fl = sizeof(from);
		fd_set rs;
		int i, len, ql = 0;

		if (fresh || s < 0) {
			fresh = 0;
			if (s >= 0)
				lwip_close(s);
			snprintf(host, sizeof(host), "%s.local", host_name());
			for (i = 0; host[i]; i++)	/* as asked() has it */
				if (host[i] >= 'A' && host[i] <= 'Z')
					host[i] += 32;
			snprintf(old, sizeof(old), "dgw-%s.local", dev_id);
			snprintf(inst, sizeof(inst), "dgw-%s." SERVICE, dev_id);
			s = join();
			if (s < 0) {
				os_thread_sleep(os_msec_to_ticks(5000));
				continue;
			}
			burst = 3;
		}
		if (again) {
			again = 0;
			burst = 3;
		}
		if (burst || now - last > ANNOUNCE_MS) {
			announce(s);
			last = now;
			burst -= burst > 0;
		}
		FD_ZERO(&rs);
		FD_SET(s, &rs);
		if (lwip_select(s + 1, &rs, NULL, NULL, &tv) <= 0)
			continue;
		len = lwip_recvfrom(s, in, sizeof(in), 0,
				    (struct sockaddr *)&from, &fl);
		if (len <= 0 || !asked(in, len, &ql))
			continue;
		if (from.sin_port == htons(PORT)) {
			announce(s);
		} else if (ql > 0 && ql < 100) {	/* plain DNS client */
			build(in[0] << 8 | in[1], in + 12, ql, own_ip());
			lwip_sendto(s, out, n, 0, (struct sockaddr *)&from, fl);
		}
	}
}

void mdns_changed(void)
{
	again = 1;
}

void mdns_start(void)
{
	static os_thread_t thread;
	static os_thread_stack_define(stack, 2048);
	static int started;

	fresh = 1;
	if (started)
		return;
	started = 1;
	os_thread_create(&thread, "mdns", mdns_main, NULL, &stack, OS_PRIO_3);
}
