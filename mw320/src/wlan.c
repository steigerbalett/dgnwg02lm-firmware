/* Starts the WLAN and keeps it: either connects to the home WLAN or opens the setup
 * WLAN. The data is in the PSM partition, module "network". */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <wlan.h>
#include <partition.h>
#include <lwip/netif.h>
#include <lwip/ip4_addr.h>
#include <wm_net.h>
#include "netz.h"

int psm_get_single(const char *module, const char *variable, char *value,
		   unsigned max_len);
int psm_set_single(const char *module, const char *variable, const char *value);

/* main.c */
void wlan_event_normal_connected(void *data);
void wlan_event_normal_link_lost(void *data);
void wlan_event_normal_connect_failed(void *data);

#define HOME "home"
#define SETUP "setup"
#define RETRY_MS 5000

static enum { OFF, JOIN, SETUP_OPEN } mode;
static volatile int joined, uap_up, trying, retry, scan_wish;
static char *setup_ssid, *setup_pass;
static struct {
	char ssid[33], key[65];
	int security;
} next;			/* data from the setup page */

/* ---- networks around ---- */

#define LIST 20
static struct found {
	char ssid[33];
	uint8_t rssi, channel;
	uint8_t security;
} list[LIST];
static volatile int list_n = -1;	/* -1 = not looked yet */

static int found_cb(unsigned int n)
{
	static struct wlan_scan_result r;
	unsigned int i;
	int k = 0, j;

	for (i = 0; i < n && k < LIST; i++) {
		if (wlan_get_scan_result(i, &r) != WM_SUCCESS || !r.ssid[0])
			continue;
		for (j = 0; j < k && strcmp(list[j].ssid, r.ssid); j++)
			;
		if (j < k)
			continue;	/* another access point of the same WLAN */
		strncpy(list[k].ssid, r.ssid, 32);
		list[k].rssi = r.rssi;
		list[k].channel = r.channel;
		list[k].security = r.wpa2 ? (r.wpa ? WLAN_SECURITY_WPA_WPA2_MIXED :
						     WLAN_SECURITY_WPA2) :
				   r.wpa3_sae ? WLAN_SECURITY_WPA3_SAE :
				   r.wpa ? WLAN_SECURITY_WPA :
				   r.wep ? WLAN_SECURITY_WEP_OPEN :
					   WLAN_SECURITY_NONE;
		k++;
	}
	list_n = k;
	return WM_SUCCESS;
}

int wlan_list_json(char *out, int size)
{
	int i, n = snprintf(out, size, "{\"networks\":["), first = 1;
	const char *s;

	for (i = 0; i < list_n; i++) {
		if (n + 6 * 32 + 40 > size)
			break;
		n += snprintf(out + n, size - n, "%s{\"ssid\":\"", first ? "" : ",");
		first = 0;
		for (s = list[i].ssid; *s; s++) {
			if ((unsigned char)*s < 32 || *s == '"' || *s == '\\')
				n += snprintf(out + n, size - n, "\\u%04x", *s);
			else
				out[n++] = *s;
		}
		n += snprintf(out + n, size - n, "\",\"security\":%d,\"rssi\":%d}",
			      list[i].security, -list[i].rssi);
	}
	n += snprintf(out + n, size - n, "]}");
	scan_wish = 1;		/* fresh ones for the next time */
	return n;
}

/* ---- home WLAN ---- */

static char secret[2][65];

void wlan_hide(char *text)
{
	char *p;
	int i;

	for (i = 0; i < 2; i++)
		for (p = text; secret[i][0] && (p = strstr(p, secret[i]));
		     p += strlen(secret[i]))
			memset(p, '*', strlen(secret[i]));
}

static int add_home(const char *ssid, const char *key, int security)
{
	static struct wlan_network n;
	int rc;

	strncpy(secret[0], ssid, 64);
	strncpy(secret[1], key, 64);
	memset(&n, 0, sizeof(n));
	strcpy(n.name, HOME);
	strncpy(n.ssid, ssid, sizeof(n.ssid) - 1);
	n.type = WLAN_BSS_TYPE_STA;
	n.role = WLAN_BSS_ROLE_STA;
	n.ip.ipv4.addr_type = ADDR_TYPE_DHCP;
	n.security.type = security;
	if (security != WLAN_SECURITY_NONE) {
		strncpy(n.security.psk, key, sizeof(n.security.psk) - 1);
		n.security.psk_len = strlen(n.security.psk);
	}
	wlan_remove_network(HOME);
	rc = wlan_add_network(&n);
	memset(&n, 0, sizeof(n));
	return rc;
}

static int security_of(const char *stored, const char *key)
{
	int s = stored[0] ? atoi(stored) : -1;

	if (!key[0])
		return WLAN_SECURITY_NONE;
	/* the numbers are the same in both SDKs, unknown ones: WPA2 */
	if ((s >= WLAN_SECURITY_WEP_OPEN && s <= WLAN_SECURITY_WPA_WPA2_MIXED) ||
	    s == WLAN_SECURITY_WPA3_SAE)
		return s;
	return WLAN_SECURITY_WPA2;
}

static void join(void)
{
	char ssid[33] = "", key[65] = "", sec[8] = "";

	psm_get_single("network", "ssid", ssid, sizeof(ssid));
	psm_get_single("network", "passphrase", key, sizeof(key));
	psm_get_single("network", "security", sec, sizeof(sec));
	if (!ssid[0] || add_home(ssid, key, security_of(sec, key)) != WM_SUCCESS ||
	    wlan_connect(HOME) != WM_SUCCESS)
		retry = 1;
	memset(key, 0, sizeof(key));
}

static void store_next(void)
{
	char s[8];

	snprintf(s, sizeof(s), "%d", next.security);
	psm_set_single("network", "ssid", next.ssid);
	psm_set_single("network", "passphrase", next.key);
	psm_set_single("network", "security", s);
	/* belong to the WLAN before */
	psm_set_single("network", "bssid", "");
	psm_set_single("network", "channel", "0");
	psm_set_single("network", "lan", "DYNAMIC");
	memset(&next, 0, sizeof(next));
}

int wlan_try(const char *ssid, const char *key, int security)
{
	int n = strlen(key);

	if (mode != SETUP_OPEN || trying || !ssid[0] || strlen(ssid) > 32 || n > 64 ||
	    (security && n < (security <= WLAN_SECURITY_WEP_SHARED ? 5 : 8)))
		return -1;
	strcpy(next.ssid, ssid);
	strcpy(next.key, security ? key : "");
	next.security = security;
	trying = 1;		/* wlan_main() does it, the answer goes out first */
	return 0;
}

/* ---- setup WLAN ---- */

static void open_setup(void)
{
	static struct wlan_network n;
	uint8_t mac[6] = { 0 };

	wlan_get_mac_address(mac);
	wlan_initialize_uap_network(&n);	/* 192.168.10.1 */
	strcpy(n.name, SETUP);
	snprintf(n.ssid, sizeof(n.ssid), "%s-%02x%02x", setup_ssid, mac[4], mac[5]);
	n.security.type = WLAN_SECURITY_WPA2;
	strncpy(n.security.psk, setup_pass, sizeof(n.security.psk) - 1);
	n.security.psk_len = strlen(n.security.psk);
	wlan_remove_network(SETUP);
	if (wlan_add_network(&n) != WM_SUCCESS || wlan_start_network(SETUP) != WM_SUCCESS)
		retry = 1;
}

/* ---- events of the connection manager, in its thread ---- */

static int event(enum wlan_event_reason why, void *data)
{
	switch (why) {
	case WLAN_REASON_INITIALIZED:
		wmprintf("[wlan] bereit\r\n");
		retry = 1;
		break;
	case WLAN_REASON_INITIALIZATION_FAILED:
		wmprintf("[wlan] Start fehlgeschlagen\r\n");
		break;
	case WLAN_REASON_SUCCESS:
		joined = 1;
		if (mode == SETUP_OPEN) {
			store_next();
			trying = 0;
		}
		wlan_event_normal_connected(data);
		break;
	case WLAN_REASON_CONNECT_FAILED:
	case WLAN_REASON_NETWORK_NOT_FOUND:
	case WLAN_REASON_NETWORK_AUTH_FAILED:
	case WLAN_REASON_ADDRESS_FAILED:
	case WLAN_REASON_LINK_LOST:
	case WLAN_REASON_USER_DISCONNECT:
		wmprintf("[wlan] getrennt, Grund %d\r\n", why);
		if (joined)
			wlan_event_normal_link_lost(data);
		else
			wlan_event_normal_connect_failed(data);
		joined = 0;
		if (mode == SETUP_OPEN)
			trying = 0;
		else
			retry = 1;
		break;
	case WLAN_REASON_UAP_SUCCESS:
		uap_up = 1;
		dhcpd_start();
		wmprintf("[wlan] Einrichtungs-WLAN offen\r\n");
		break;
	case WLAN_REASON_UAP_START_FAILED:
	case WLAN_REASON_UAP_STOPPED:
		uap_up = 0;
		if (mode == SETUP_OPEN)
			retry = 1;
		break;
	default:
		break;
	}
	return 0;
}

/* own thread: what the events ask for, so that nothing blocks the connection manager */
static void wlan_main(os_thread_arg_t arg)
{
	int waited = 0, before = 0;

	while (1) {
		os_thread_sleep(os_msec_to_ticks(500));
		if (mode == SETUP_OPEN && trying == 1) {
			trying = 2;
			os_thread_sleep(os_msec_to_ticks(1000));
			if (add_home(next.ssid, next.key, next.security) !=
			    WM_SUCCESS || wlan_connect(HOME) != WM_SUCCESS) {
				trying = 0;
				wlan_event_normal_connect_failed(NULL);
			}
		}
		if (mode == SETUP_OPEN && uap_up && scan_wish && !trying) {
			scan_wish = 0;
			wlan_scan(found_cb);
		}
		if (!retry)
			continue;
		if (mode == SETUP_OPEN && list_n < 0 && waited < 12) {
			/* looks around before the setup WLAN opens, so the page
			 * has the list at once */
			if (!waited++)
				wlan_scan(found_cb);
			continue;
		}
		if (before++)
			os_thread_sleep(os_msec_to_ticks(RETRY_MS));
		retry = 0;
		if (mode == JOIN) {
			wmprintf("[wlan] verbinde\r\n");
			join();
		} else
			open_setup();
	}
}

int wlan_firmware(flash_desc_t *fl);	/* start.c */

void wm_wlan_start(char *ssid, char *pass)
{
	static os_thread_t t;
	static os_thread_stack_define(stack, 3072);
	char c[8] = "";
	flash_desc_t fl;
	int rc;

	psm_get_single("network", "configured", c, sizeof(c));
	mode = c[0] == '1' ? JOIN : SETUP_OPEN;
	setup_ssid = ssid;
	setup_pass = pass;
	netz_start();
	rc = wlan_firmware(&fl);
	wmprintf("[wlan] Firmware bei 0x%x, %d Bytes\r\n",
		 rc ? 0 : (unsigned)fl.fl_start, rc ? 0 : (int)fl.fl_size);
	if (rc == WM_SUCCESS)
		rc = wlan_init(&fl);
	if (rc == WM_SUCCESS)
		rc = wlan_start(event);
	if (rc != WM_SUCCESS) {
		wmprintf("[wlan] Fehler %d beim Start\r\n", rc);
		return;		/* alive.c restarts, then the other bank follows */
	}
	os_thread_create(&t, "wlan", wlan_main, NULL, &stack, OS_PRIO_3);
}

int app_network_ip_get(char *ip)
{
	struct wlan_ip_config a;
	ip4_addr_t x;

	if (wlan_get_address(&a) != WM_SUCCESS)
		return -WM_FAIL;
	x.addr = a.ipv4.address;
	ip4addr_ntoa_r(&x, ip, 16);
	return WM_SUCCESS;
}
