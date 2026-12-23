/* lwIP 2.2 on the 88MW300 with FreeRTOS */
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#include <stddef.h>
#include <stdint.h>

#define NO_SYS				0
#define SYS_LIGHTWEIGHT_PROT		1
/* a call goes through the thread of lwIP, so the threads of the firmware
 * need little stack */
#define LWIP_TCPIP_CORE_LOCKING		0

/* memory: everything from the heap of FreeRTOS */
#define MEM_ALIGNMENT			4
#define MEM_LIBC_MALLOC			1
#define MEMP_MEM_MALLOC			1
#define mem_clib_malloc			pvPortMalloc
#define mem_clib_free			vPortFree
#define mem_clib_calloc			dgw_calloc
void *pvPortMalloc(size_t n);
void vPortFree(void *p);
void *dgw_calloc(size_t n, size_t size);
#define MEMP_NUM_NETCONN		24	/* sockets */
#define MEMP_NUM_TCP_PCB		24
#define MEMP_NUM_TCP_PCB_LISTEN		4
#define MEMP_NUM_UDP_PCB		8
#define MEMP_NUM_REASSDATA		2
#define IP_REASS_MAX_PBUFS		6
#define PBUF_POOL_SIZE			8

#define LWIP_IPV4			1
#define LWIP_IPV6			0
#define LWIP_ARP			1
#define LWIP_ICMP			1
#define LWIP_IGMP			1
#define LWIP_UDP			1
#define LWIP_TCP			1
#define LWIP_DHCP			1
#define LWIP_DHCP_DOES_ACD_CHECK	0
#define LWIP_DNS			1
#define DNS_TABLE_SIZE			4
#define LWIP_RAW			0
#define LWIP_AUTOIP			0
#define ARP_QUEUEING			1
#define ETHARP_SUPPORT_STATIC_ENTRIES	0

#define TCP_MSS				1460
#define TCP_WND				(8 * TCP_MSS)
#define TCP_SND_BUF			(4 * TCP_MSS)
#define TCP_SND_QUEUELEN		16
#define TCP_QUEUE_OOSEQ			1
#define TCP_OOSEQ_MAX_PBUFS		8
#define TCP_LISTEN_BACKLOG		1
#define TCP_MSL				5000UL	/* TIME_WAIT 10 s instead of 2 min */

#define LWIP_ERRNO_STDINCLUDE		1	/* errno of newlib */
#define LWIP_SOCKET			1
#define LWIP_NETCONN			1
#define LWIP_NETIF_API			1
#define LWIP_COMPAT_SOCKETS		0	/* lwip_send() and so on */
#define LWIP_POSIX_SOCKETS_IO_NAMES	0
#define LWIP_SO_RCVTIMEO		1
#define LWIP_SO_SNDTIMEO		1
#define LWIP_TCP_KEEPALIVE		1
#define SO_REUSE			1
#define LWIP_TIMEVAL_PRIVATE		0
#define LWIP_MULTICAST_TX_OPTIONS	1

#define LWIP_NETIF_HOSTNAME		1
#define LWIP_NETIF_STATUS_CALLBACK	1
#define LWIP_NETIF_LINK_CALLBACK	0
#define LWIP_SINGLE_NETIF		0
#define LWIP_SUPPORT_CUSTOM_PBUF	1

#define TCPIP_THREAD_NAME		"lwip"
#define TCPIP_THREAD_STACKSIZE		4096	/* bytes */
#define TCPIP_THREAD_PRIO		5
#define DEFAULT_THREAD_STACKSIZE	2048
#define DEFAULT_THREAD_PRIO		3
#define TCPIP_MBOX_SIZE			32
#define DEFAULT_TCP_RECVMBOX_SIZE	16
#define DEFAULT_UDP_RECVMBOX_SIZE	8
#define DEFAULT_ACCEPTMBOX_SIZE		8

/* asks a server for the time (netz_time() in netz.c) */
#define SNTP_SERVER_DNS			1
#define SNTP_CHECK_RESPONSE		1	/* only from this server */
#define SNTP_STARTUP_DELAY		0
#define SNTP_SET_SYSTEM_TIME(s)		clock_set(s, NULL)
void clock_set(uint32_t now, const char *tz);

#define LWIP_STATS			0
#define CHECKSUM_BY_HARDWARE		0

/* the start number of a TCP connection must not be guessable */
#define LWIP_HOOK_FILENAME		"netz_hook.h"
#define LWIP_HOOK_TCP_ISN(a, b, c, d)	netz_random()

#endif
