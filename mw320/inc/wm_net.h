/* Functions the connection manager of the SDK expects from the network. In netz.c,
 * instead of those for FreeRTOS+TCP in the SDK. */
#ifndef WM_NET_H
#define WM_NET_H
#include <wlan.h>

void net_wlan_init(void);
int net_configure_address(struct wlan_ip_config *addr, void *handle);
void net_configure_dns(struct wlan_ip_config *ip, enum wlan_bss_role role);
void net_interface_down(void *handle);
void net_interface_dhcp_stop(void *handle);
int net_get_if_addr(struct wlan_ip_config *addr, void *handle);
void *net_get_mlan_handle(void);
void *net_get_uap_handle(void);
#endif
