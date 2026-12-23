#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
int real_server(int port) { int s = socket(AF_INET, SOCK_STREAM, 0), o = 1; struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &o, sizeof o); return bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4) ? -1 : s; }
int real_accept(int s) { return accept(s, 0, 0); }
int real_select(int n, void *r, void *tv) { return select(n, r, 0, 0, tv); }
