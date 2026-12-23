/* network part of the firmware with the SDK of Amazon FreeRTOS */
#ifndef NETZ_H
#define NETZ_H
#include <stdint.h>

struct netif;

/* netz.c */
void netz_start(void);			/* lwIP and both interfaces */
struct netif *netz_uap(void);
uint32_t netz_lost(void);		/* received frames thrown away */
uint32_t netz_random(void);

/* start.c */
const char *netz_hostname(void);

/* early.c: the way back when this firmware does not even start */
void early_start(void);
void early_clocks(void);
void early_done(void);

/* log.c: the last lines of the output, see LOG_KEEP in dgw.h */
void log_ready(void);			/* log_add() may be used from here on */
void log_start(void);			/* the console goes there as well */
void log_add(const char *s);

/* dhcpd.c, 192.168.10.x for the setup WLAN */
void dhcpd_start(void);
int dhcpd_answer(const uint8_t *in, int len, uint8_t *out);	/* length, 0 = none */
#define DHCPD_MAX 300

/* wlan.c */
void wm_wlan_start(char *ssid, char *pass);
int app_network_ip_get(char *ip);
void wlan_hide(char *text);	/* name and password of the WLAN become *** */
int wlan_list_json(char *out, int size);	/* networks around, for the setup page */
/* data from the setup page, 0 = the attempt has started */
int wlan_try(const char *ssid, const char *key, int security);

#endif
