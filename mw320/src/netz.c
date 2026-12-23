/* Connects the WLAN driver of the SDK with lwIP.
 *
 * The driver was made for FreeRTOS+TCP: it asks for a buffer, fills it and sends it
 * as an event to the network thread. The three functions of FreeRTOS+TCP it uses
 * for that are here, with lwIP behind them. The connection manager (libwlcmgr.a)
 * calls the net_...() functions of wm_net.h. */
#include <string.h>
#include <FreeRTOS.h>
#include <task.h>
#include <list.h>
#include <wmtypes.h>
#include <wmerrno.h>
#include <wmstdio.h>
#include <wifi.h>
#include <wlan.h>
#include <wm_net.h>
#include <lwip/tcpip.h>
#include <lwip/netifapi.h>
#include <lwip/etharp.h>
#include <lwip/dhcp.h>
#include <lwip/dns.h>
#include <lwip/igmp.h>
#include <lwip/apps/sntp.h>
#include <netif/ethernet.h>
#include "netz.h"

#define TX_HEAD 26		/* room of the driver in front of a frame */
#define DHCP_WAIT_MS 60000

/* from the driver */
extern uint8_t outbuf[2048];
bool mlan_is_amsdu(const uint8_t *data);
uint8_t *mlan_get_payload(const uint8_t *data, uint16_t *len, int *interface);
int wrapper_wlan_handle_amsdu_rx_packet(const uint8_t *data, uint16_t len);

static struct iface {
	struct netif nif;
	uint8_t id;		/* BSS_TYPE_STA or BSS_TYPE_UAP */
	char name[2];
	int dhcp;		/* waits for an address or has one */
} sta = { .id = BSS_TYPE_STA, .name = "st" }, uap = { .id = BSS_TYPE_UAP, .name = "ap" };

static volatile uint32_t rx_lost;

uint32_t netz_lost(void) { return rx_lost; }
struct netif *netz_uap(void) { return &uap.nif; }

/* ---- received frames ---- */

/* NetworkBufferDescriptor_t of FreeRTOS+TCP 2.3 (MIT) */
struct buffer {
	ListItem_t item;
	uint32_t ip;
	uint8_t *frame;
	size_t len;
	uint16_t port, bound;
};

/* and what lwIP needs, in one block of memory */
struct rx {
	struct buffer b;
	struct pbuf_custom p;
	uint8_t data[];
};

struct buffer *pxGetNetworkBufferWithDescriptor(size_t size, TickType_t wait)
{
	struct rx *r = pvPortMalloc(sizeof(*r) + size);

	if (!r) {
		rx_lost++;
		return NULL;
	}
	memset(r, 0, sizeof(*r));
	r->b.frame = r->data;
	r->b.len = size;
	return &r->b;
}

void vReleaseNetworkBufferAndDescriptor(struct buffer *b)
{
	vPortFree(b);
}

static void rx_free(struct pbuf *p)
{
	vPortFree((char *)p - offsetof(struct rx, p));
}

/* hands the frame to the thread of lwIP, 0 = the buffer still belongs to the caller */
static int deliver(struct iface *i, struct buffer *b)
{
	struct rx *r = (struct rx *)b;
	struct pbuf *p;

	if (!netif_is_up(&i->nif) || b->len < SIZEOF_ETH_HDR)
		return 0;
	r->p.custom_free_function = rx_free;
	p = pbuf_alloced_custom(PBUF_RAW, b->len, PBUF_REF, &r->p, b->frame, b->len);
	if (p && i->nif.input(p, &i->nif) == ERR_OK)
		return 1;
	rx_lost++;
	return 0;
}

struct event {			/* IPStackEvent_t */
	int type;
	void *data;
};
#define EVENT_RX 1		/* eNetworkRxEvent */

/* frames that the driver has taken apart itself (A-MSDU). They always come from
 * the access point. */
BaseType_t xSendEventStructToIPTask(const struct event *e, TickType_t wait)
{
	return e->type == EVENT_RX && deliver(&sta, e->data) ? pdPASS : pdFAIL;
}

static void data_in(const uint8_t interface, const uint8_t *data, const uint16_t len)
{
	uint16_t n = 0;
	int from = interface;
	const uint8_t *frame;
	struct buffer *b;

	if (interface != BSS_TYPE_STA && interface != BSS_TYPE_UAP)
		return;
	if (mlan_is_amsdu(data)) {
		wrapper_wlan_handle_amsdu_rx_packet(data, len);
		return;
	}
	frame = mlan_get_payload(data, &n, &from);
	if (!frame || !n || n > len)
		return;
	b = pxGetNetworkBufferWithDescriptor(n, 0);
	if (!b)
		return;
	memcpy(b->frame, frame, n);
	if (!deliver(interface == BSS_TYPE_UAP ? &uap : &sta, b))
		vReleaseNetworkBufferAndDescriptor(b);
}

/* ---- sent frames, always in the thread of lwIP ---- */

static int quiet;

static err_t data_out(struct netif *nif, struct pbuf *p)
{
	struct iface *i = nif->state;

	if (quiet)
		return ERR_IF;
	if (p->tot_len > sizeof(outbuf) - TX_HEAD)
		return ERR_BUF;
	memset(outbuf, 0, TX_HEAD);
	pbuf_copy_partial(p, outbuf + TX_HEAD, p->tot_len, 0);
	/* no room in the chip: TCP sends the frame again */
	return wifi_low_level_output(i->id, outbuf + TX_HEAD, p->tot_len) ==
	       WM_SUCCESS ? ERR_OK : ERR_MEM;
}

/* ---- addresses ---- */

static void dhcp_late(void *arg)
{
	struct iface *i = arg;

	if (i->dhcp && ip4_addr_isany_val(*netif_ip4_addr(&i->nif)))
		wlan_wlcmgr_send_msg(WIFI_EVENT_NET_DHCP_CONFIG,
				     WIFI_EVENT_REASON_FAILURE, NULL);
}

/* lwIP: a new address, or none any more */
static void changed(struct netif *nif)
{
	struct iface *i = nif->state;
	int have = !ip4_addr_isany_val(*netif_ip4_addr(nif));

	if (!i->dhcp || !netif_is_up(nif))
		return;
	if (have) {
		sys_untimeout(dhcp_late, i);
		i->dhcp = 2;
	} else if (i->dhcp != 2) {
		return;		/* has not had one yet */
	}
	wlan_wlcmgr_send_msg(WIFI_EVENT_NET_DHCP_CONFIG, have ?
			     WIFI_EVENT_REASON_SUCCESS : WIFI_EVENT_REASON_FAILURE,
			     NULL);
}

static err_t setup(struct netif *nif)
{
	struct iface *i = nif->state;

	memcpy(nif->name, i->name, 2);
	nif->output = etharp_output;
	nif->linkoutput = data_out;
	nif->mtu = 1500;
	nif->hwaddr_len = ETH_HWADDR_LEN;
	nif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP |
		     NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP;
	netif_set_status_callback(nif, changed);
	return ERR_OK;
}

/* everything about addresses happens in the thread of lwIP */
struct job {
	struct iface *i;
	struct ipv4_config ip;
	uint8_t mac[6];
};

static void stop(struct iface *i)
{
	sys_untimeout(dhcp_late, i);
	if (i->dhcp) {
		i->dhcp = 0;
		/* lwIP wants to give the address back, but mostly the connection
		 * is gone by now: nothing must get to the driver */
		quiet = 1;
		dhcp_release_and_stop(&i->nif);
		quiet = 0;
	}
}

static void start_job(void *arg)
{
	struct job *j = arg;
	struct iface *i = j->i;
	ip4_addr_t ip = { j->ip.address }, mask = { j->ip.netmask }, gw = { j->ip.gw };

	stop(i);
	memcpy(i->nif.hwaddr, j->mac, 6);
	netif_set_down(&i->nif);
	netif_set_addr(&i->nif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
	if (i == &sta) {
		netif_set_hostname(&i->nif, netz_hostname());
		netif_set_default(&i->nif);
	}
	netif_set_link_up(&i->nif);
	if (j->ip.addr_type == ADDR_TYPE_DHCP) {
		i->dhcp = 1;
		netif_set_up(&i->nif);
		sys_timeout(DHCP_WAIT_MS, dhcp_late, i);
		dhcp_start(&i->nif);
	} else {
		netif_set_addr(&i->nif, &ip, &mask, &gw);
		netif_set_up(&i->nif);
	}
	vPortFree(j);
}

static void down_job(void *arg)
{
	struct iface *i = arg;

	stop(i);
	netif_set_down(&i->nif);
	netif_set_link_down(&i->nif);
}

static void dhcp_stop_job(void *arg)
{
	stop(arg);
}

int net_configure_address(struct wlan_ip_config *addr, void *handle)
{
	struct job *j;

	if (!addr || !handle)
		return -WM_E_INVAL;
	j = pvPortMalloc(sizeof(*j));
	if (!j)
		return -WM_E_NOMEM;
	j->i = handle;
	j->ip = addr->ipv4;
	wlan_get_mac_address(j->mac);
	if (tcpip_callback(start_job, j) != ERR_OK) {
		vPortFree(j);
		return -WM_FAIL;
	}
	/* what the connection manager waits for; with DHCP another one follows
	 * from changed() */
	wlan_wlcmgr_send_msg(handle == &uap ? WIFI_EVENT_UAP_NET_ADDR_CONFIG :
			     WIFI_EVENT_NET_STA_ADDR_CONFIG,
			     WIFI_EVENT_REASON_SUCCESS, NULL);
	return WM_SUCCESS;
}

void net_configure_dns(struct wlan_ip_config *ip, enum wlan_bss_role role)
{
	ip_addr_t a;

	if (role == WLAN_BSS_ROLE_UAP || ip->ipv4.addr_type != ADDR_TYPE_STATIC)
		return;		/* DHCP sets it */
	ip_addr_set_ip4_u32(&a, ip->ipv4.dns1);
	dns_setserver(0, &a);
	ip_addr_set_ip4_u32(&a, ip->ipv4.dns2);
	dns_setserver(1, &a);
}

void net_interface_down(void *handle)
{
	tcpip_callback(down_job, handle);
}

void net_interface_dhcp_stop(void *handle)
{
	tcpip_callback(dhcp_stop_job, handle);
}

int net_get_if_addr(struct wlan_ip_config *addr, void *handle)
{
	struct iface *i = handle;

	addr->ipv4.address = netif_ip4_addr(&i->nif)->addr;
	addr->ipv4.netmask = netif_ip4_netmask(&i->nif)->addr;
	addr->ipv4.gw = netif_ip4_gw(&i->nif)->addr;
	addr->ipv4.dns1 = ip_addr_get_ip4_u32(dns_getserver(0));
	addr->ipv4.dns2 = ip_addr_get_ip4_u32(dns_getserver(1));
	return WM_SUCCESS;
}

/* ---- the time from a server, once an hour ---- */

#ifndef DGW_MINI
static void time_job(void *arg)
{
	static char server[64];

	sntp_stop();
	strncpy(server, arg, sizeof(server) - 1);
	sntp_setoperatingmode(SNTP_OPMODE_POLL);
	sntp_setservername(0, server);
	sntp_init();
}

/* server has to stay as it is, for example in the settings */
void netz_time(const char *server)
{
	tcpip_callback(time_job, (void *)server);
}
#endif

void *net_get_mlan_handle(void) { return &sta; }
void *net_get_uap_handle(void) { return &uap; }

void netz_start(void)
{
	static int done;

	if (done)
		return;
	done = 1;
	tcpip_init(NULL, NULL);
	netifapi_netif_add(&sta.nif, NULL, NULL, NULL, &sta, setup, tcpip_input);
	netifapi_netif_add(&uap.nif, NULL, NULL, NULL, &uap, setup, tcpip_input);
}

/* the connection manager calls this when the chip is ready */
void net_wlan_init(void)
{
	static int done;

	if (done)
		return;
	done = 1;
	netz_start();
	wifi_register_data_input_callback(data_in);
	wlan_wlcmgr_send_msg(WIFI_EVENT_NET_INTERFACE_CONFIG,
			     WIFI_EVENT_REASON_SUCCESS, NULL);
}
