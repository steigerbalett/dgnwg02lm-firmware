/* Ueberwachung und Senden fuer Tests ohne alive.c */
void alive(int who) {} void alive_wlan(int up) {} uint32_t uptime_s(void) { return host_ms() / 1000; } int heap_min(void) { return 43210; }
int lwip_getsockopt(int fd, int l, int o, void *v, socklen_t *n) { return 0; }
int net_send(int fd, const void *b, int n, int ms) { const char *p = b; while (n > 0) { int r = lwip_send(fd, p, n, 0); if (r <= 0) return -1; p += r; n -= r; } return 0; }
