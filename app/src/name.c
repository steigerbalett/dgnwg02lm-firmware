/* The host name: what the router shows (DHCP) and, with .local behind it, what
 * mDNS answers. Without a setting it is DGNWG02LM-XXXX with the end of the MAC
 * address, the same as the name of the setup WLAN. The name for people may be
 * any text, Home Assistant takes it over. */
#include <stdio.h>
#include <string.h>
#include "dgw.h"

static char def[16] = "DGNWG02LM";
static int known;		/* 1 = def has the MAC address */

/* letters, digits and - (not at the ends), as RFC 1123 wants it */
int host_ok(const char *s)
{
	int i, n = strlen(s);

	if (n < 1 || n >= CFG_HOST || s[0] == '-' || s[n - 1] == '-')
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= '0' && s[i] <= '9') || s[i] == '-' ||
		      ((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z')))
			return 0;
	return 1;
}

const char *host_default(void)
{
	return def;
}

const char *host_name(void)
{
	return host_ok(cfg.hostname) ? cfg.hostname : def;
}

const char *dev_name(void)
{
	return text_ok(cfg.dev_name) ? cfg.dev_name : DGW_PRODUCT;
}

/* The MAC address is there once the WLAN chip runs, but nothing tells when. So the
 * sensor thread calls this all the time, connecting takes much longer than its 20 ms. */
void host_step(void)
{
	uint8_t mac[6] = { 0 };

	if (known || wlan_get_mac_address(mac) != 0 ||
	    !(mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]))
		return;
	snprintf(def, sizeof(def), "DGNWG02LM-%02X%02X", mac[4], mac[5]);
	known = 1;
	wmprintf("[dgw] Hostname %s\r\n", host_name());
}
