/* For the emulator: stands in for the closed WLAN libraries of the SDK. Everything else
 * of the firmware is the real one. emu.py answers the emu_...() calls. */
#include <string.h>
#include <wlan.h>
#include <wifi.h>
#include <wm_os.h>
#include <flash.h>
#include <wm_net.h>

/* replaced by emu.py while running */
int __attribute__((noipa)) emu_event(int *arg) { __asm volatile(""); return 0; }
int __attribute__((noipa)) emu_wait(void) { __asm volatile(""); return 2; }
int __attribute__((noipa)) emu_rx(uint8_t *b, int max, int *from) { __asm volatile(""); return 0; }
void __attribute__((noipa)) emu_tx(const uint8_t *b, int len, int to) { __asm volatile(""); }
void __attribute__((noipa)) emu_call(const char *what, const void *data, int n) { __asm volatile(""); }

enum { E_READY = 1, E_LINK, E_LOST, E_UAP, E_NOT_FOUND };	/* emu_event() */

uint8_t outbuf[2048];
static int (*cb)(enum wlan_event_reason, void *);
static void (*input)(const uint8_t, const uint8_t *, const uint16_t);
static os_queue_t q;
static os_thread_t t;
static struct wlan_network sta, uap;
static int up, uap_running, linked;
struct msg { int event, reason; };

int wlan_wlcmgr_send_msg(enum wifi_event event, int reason, void *data)
{
	struct msg m = { event, reason };

	return xQueueSend(q, &m, 1000) == pdPASS ? 0 : -1;
}

int wifi_register_data_input_callback(void (*f)(const uint8_t, const uint8_t *, const uint16_t))
{
	input = f;
	return 0;
}

/* the "chip" puts 4 bytes in front of a frame here */
bool mlan_is_amsdu(const uint8_t *d) { return d[0] == 1; }
uint8_t *mlan_get_payload(const uint8_t *d, uint16_t *len, int *interface)
{
	*len = d[2] | d[3] << 8;
	return (uint8_t *)d + 4;
}

/* FreeRTOS+TCP, as far as the driver uses it */
struct nb { ListItem_t i; uint32_t ip; uint8_t *frame; size_t len; uint16_t a, b; };
struct nb *pxGetNetworkBufferWithDescriptor(size_t n, TickType_t w);
void vReleaseNetworkBufferAndDescriptor(struct nb *b);
struct ev { int type; void *data; };
BaseType_t xSendEventStructToIPTask(const struct ev *e, TickType_t w);

int wrapper_wlan_handle_amsdu_rx_packet(const uint8_t *d, uint16_t len)
{
	int n = d[2] | d[3] << 8;
	struct nb *b = pxGetNetworkBufferWithDescriptor(n + 100, 0);
	struct ev e = { 1, b };

	if (!b)
		return -1;
	memcpy(b->frame, d + 4, n);
	b->len = n;
	if (xSendEventStructToIPTask(&e, 0) != pdPASS) {
		vReleaseNetworkBufferAndDescriptor(b);
		return -1;
	}
	return 0;
}

int wifi_low_level_output(const uint8_t to, const uint8_t *b, const uint16_t len)
{
	if (b != outbuf + 26)
		emu_call("falscher Puffer", b, len);
	memset(outbuf, 0xee, 26);	/* the driver writes its header there */
	emu_tx(b, len, to);
	return 0;
}

static void chip(void *arg)
{
	static uint8_t b[1700];
	struct msg m;
	int a, n, from;

	while (1) {
		while ((n = emu_rx(b, sizeof(b), &from)) > 0)
			if (input)
				input(from, b, n);
		switch (emu_event(&a)) {
		case E_READY:
			net_wlan_init();
			break;
		case E_LINK:
			linked = 1;
			net_configure_address(&sta.ip, net_get_mlan_handle());
			break;
		case E_LOST:
			linked = 0;
			net_interface_dhcp_stop(net_get_mlan_handle());
			net_interface_down(net_get_mlan_handle());
			up = 0;
			cb(WLAN_REASON_LINK_LOST, NULL);
			break;
		case E_NOT_FOUND:
			cb(WLAN_REASON_NETWORK_NOT_FOUND, NULL);
			break;
		case E_UAP:
			net_configure_address(&uap.ip, net_get_uap_handle());
			break;
		}
		if (xQueueReceive(q, &m, emu_wait()) != pdPASS)
			continue;
		if (m.event == WIFI_EVENT_NET_INTERFACE_CONFIG)
			cb(WLAN_REASON_INITIALIZED, NULL);
		else if (m.event == WIFI_EVENT_UAP_NET_ADDR_CONFIG) {
			uap_running = 1;
			cb(WLAN_REASON_UAP_SUCCESS, NULL);
		} else if (m.event == WIFI_EVENT_NET_DHCP_CONFIG && linked) {
			if (m.reason != WIFI_EVENT_REASON_SUCCESS) {
				linked = up = 0;
				net_interface_down(net_get_mlan_handle());
				cb(WLAN_REASON_ADDRESS_FAILED, NULL);
			} else if (up) {
				cb(WLAN_REASON_ADDRESS_SUCCESS, NULL);
			} else {
				up = 1;
				cb(WLAN_REASON_SUCCESS, NULL);
			}
		}
	}
}

int wlan_init(flash_desc_t *fl)
{
	uint8_t h[16];
	mdev_t *d = flash_drv_open(fl->fl_dev);

	flash_drv_read(d, h, sizeof(h), fl->fl_start);
	emu_call("wlan_init", h, sizeof(h));
	return 0;
}

int wlan_start(int (*f)(enum wlan_event_reason, void *))
{
	cb = f;
	q = xQueueCreate(8, sizeof(struct msg));
	xTaskCreate(chip, "wlcmgr", 1024, NULL, 4, NULL);
	return 0;
}

int wlan_add_network(struct wlan_network *n)
{
	*(n->role == WLAN_BSS_ROLE_UAP ? &uap : &sta) = *n;
	return 0;
}

int wlan_remove_network(const char *name) { return 0; }

int wlan_connect(char *name)
{
	char s[200];

	snprintf(s, sizeof(s), "%s|%s|%d", sta.ssid, sta.security.psk, sta.security.type);
	emu_call("wlan_connect", s, strlen(s));
	/* the libraries may print such things, /log must not show them */
	wm_printf("connecting to \"%s\" with %s\r\n", sta.ssid, sta.security.psk);
	return 0;
}

int wlan_start_network(const char *name)
{
	char s[200];

	snprintf(s, sizeof(s), "%s|%s|%d", uap.ssid, uap.security.psk, uap.security.type);
	emu_call("wlan_start_network", s, strlen(s));
	return 0;
}

void wlan_initialize_uap_network(struct wlan_network *n)
{
	memset(n, 0, sizeof(*n));
	strcpy(n->name, "uap-network");
	n->type = WLAN_BSS_TYPE_UAP;
	n->role = WLAN_BSS_ROLE_UAP;
	n->ip.ipv4.addr_type = ADDR_TYPE_STATIC;
	n->ip.ipv4.address = n->ip.ipv4.gw = 0x010aa8c0;	/* 192.168.10.1 */
	n->ip.ipv4.netmask = 0x00ffffff;
}

static int (*scan_cb)(unsigned);
static void scan_thread(void *arg)
{
	os_thread_sleep(300);
	scan_cb(4);
	vTaskDelete(NULL);
}

int wlan_scan(int (*f)(unsigned))
{
	scan_cb = f;
	emu_call("wlan_scan", "", 0);
	xTaskCreate(scan_thread, "scan", 512, NULL, 3, NULL);
	return 0;
}

int wlan_get_scan_result(unsigned i, struct wlan_scan_result *r)
{
	memset(r, 0, sizeof(*r));
	strcpy(r->ssid, i == 0 ? "Heim" : i == 1 ? "K\303\274che \"5\"" : i == 2 ? "Heim" : "offen");
	r->rssi = 50 + i;
	r->wpa2 = i < 3;
	return 0;
}

int wlan_get_address(struct wlan_ip_config *a)
{
	if (!up)
		return -1;
	return net_get_if_addr(a, net_get_mlan_handle());
}

int wlan_get_mac_address(uint8_t *m) { memcpy(m, "\x04\xcf\x8c\xa1\xb2\xc3", 6); return 0; }
int wlan_get_current_rssi(short *r) { *r = -61; return 0; }
int is_uap_started(void) { return uap_running; }
int wifi_set_mac_multicast_addr(const char *m, uint32_t n) { return 0; }
