/* lwIP-Aufrufe auf echte Sockets abgebildet, fuer sim_ha.c. Port 80 -> 8180. GitHub: Port 443 -> 8443, bei tests/github.py */
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/time.h>
struct lw { int fam; uint16_t port; uint32_t ip; };
static struct sockaddr_in to(const struct lw *l) { struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = l->port == htons(80) ? htons(8180) : l->port == htons(443) ? htons(8443) : l->port, .sin_addr.s_addr = l->ip }; return a; }
static void from(struct lw *l, const struct sockaddr_in *a) { l->fam = 2; l->port = a->sin_port; l->ip = a->sin_addr.s_addr; }
static int fl(int f) { return MSG_NOSIGNAL | (f & 8 ? MSG_DONTWAIT : 0); }
int lwip_socket(int a, int t, int c) { return socket(AF_INET, t == 2 ? SOCK_DGRAM : SOCK_STREAM, 0); }
int lwip_close(int fd) { return close(fd); }
int lwip_recv(int fd, void *b, int n, int f) { return recv(fd, b, n, fl(f)); }
int lwip_send(int fd, const void *b, int n, int f) { return send(fd, b, n, fl(f)); }
/* jeder Simulator nur an seiner Adresse, damit mehrere gleichzeitig laufen koennen (nicht bei mDNS) */
extern char dev_ip[16];
int lwip_bind(int fd, struct lw *l, int n) { struct sockaddr_in a = to(l); int t = 0; socklen_t s = sizeof t; getsockopt(fd, SOL_SOCKET, SO_TYPE, &t, &s); if (t == SOCK_STREAM) a.sin_addr.s_addr = inet_addr(dev_ip); return bind(fd, (void *)&a, sizeof a); }
int lwip_listen(int fd, int n) { return listen(fd, n); }
int lwip_accept(int fd, struct lw *l, void *x) { struct sockaddr_in a; socklen_t s = sizeof a; int r = accept(fd, (void *)&a, &s); if (r >= 0) from(l, &a); return r; }
int lwip_connect(int fd, const struct lw *l, int n) { struct sockaddr_in a = to(l); return connect(fd, (void *)&a, sizeof a); }
int lwip_ioctl(int fd, long c, void *v) { return ioctl(fd, FIONBIO, v); }
int lwip_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t) { return select(n, r, w, e, t); }
int lwip_recvfrom(int fd, void *b, int n, int f, struct lw *l, void *x) { struct sockaddr_in a; socklen_t s = sizeof a; int r = recvfrom(fd, b, n, fl(f), (void *)&a, &s); if (r >= 0) from(l, &a); return r; }
int lwip_sendto(int fd, const void *b, int n, int f, const struct lw *l, int x) { struct sockaddr_in a = to(l); return sendto(fd, b, n, fl(f), (void *)&a, sizeof a); }
int lwip_getsockopt(int fd, int l, int o, void *v, socklen_t *n) { *(int *)v = errno == EAGAIN ? 0 : errno; return 0; }
int lwip_setsockopt(int fd, int l, int o, const void *v, int n) {
	int one = 1; if (l == 0xfff && o == 4) { setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one); return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, v, n); }
	if (l == 0xfff && o == 0x1006) { int ms = *(int *)v; struct timeval t = { ms / 1000, ms % 1000 * 1000 }; return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); }
	if (l == 0 && o == 3) { setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, (const char *)v + 4, 4); return setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, v, n); }
	if (l == 0 && o == 5) return setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, v, n);
	return -1; }
struct lwhost { char **list; };
struct lwhost *lwip_gethostbyname(const char *n) { static struct lwhost h; struct hostent *e = gethostbyname(strstr(n, "github") ? "127.0.0.1" : strstr(n, "extern") ? "127.0.0.98" /* dort ist niemand */ : n); if (!e || e->h_addrtype != AF_INET) return 0; h.list = e->h_addr_list; return &h; }
