#pragma once
#include <stdint.h>
#include <string.h>
#define htons(x) __builtin_bswap16(x)
#define htonl(x) __builtin_bswap32(x)
#define AF_INET 2
#define SOCK_STREAM 1
#define SOL_SOCKET 0xfff
#define SO_REUSEADDR 4
#define SO_RCVTIMEO 0x1006
#undef SO_ERROR
#define SO_ERROR 0x1007
#include <errno.h>
#ifndef INADDR_ANY
#define INADDR_ANY 0
#endif
typedef unsigned int socklen_t;
struct sockaddr { int x; };
struct in_addr { uint32_t s_addr; };
struct sockaddr_in { int sin_family; uint16_t sin_port; struct in_addr sin_addr; };
struct ip_mreq { struct in_addr imr_multiaddr, imr_interface; };
#define SOCK_DGRAM 2
#define IPPROTO_IP 0
#define IP_ADD_MEMBERSHIP 3
#define IP_MULTICAST_TTL 5
#define MSG_DONTWAIT 0x08
#define FIONBIO 126
int inet_aton(const char *s, struct in_addr *a);
int lwip_connect(int fd, const struct sockaddr *a, int n);
int lwip_ioctl(int fd, long cmd, void *v);
int lwip_recvfrom(int fd, void *b, int n, int f, struct sockaddr *a, socklen_t *l);
int lwip_sendto(int fd, const void *b, int n, int f, const struct sockaddr *a, int l);
int lwip_recv(int fd, void *b, int n, int f);
int lwip_send(int fd, const void *b, int n, int f);
int lwip_socket(int a, int b, int c);
int lwip_getsockopt(int fd, int l, int o, void *v, socklen_t *n);
int lwip_setsockopt(int fd, int l, int o, const void *v, int n);
int lwip_bind(int fd, struct sockaddr *a, int n);
int lwip_listen(int fd, int n);
int lwip_accept(int fd, struct sockaddr *a, socklen_t *l);
int lwip_close(int fd);
#include <sys/select.h>
int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv);
