/* nachgebauter JN5169-Bootloader, benutzt von test_jn.c und sim.c */
static mdev_t udev; static int baud, pins[2] = { 1, 1 }, in_bl, resets;
static uint8_t jf[0x80000], ee_erased; static uint8_t jrx[1024]; static int rx_h, rx_t;
static uint8_t fr[300]; static int fr_n, hung, hangs; /* so oft bleibt die Router-Firmware beim Start haengen */ int bad_write_at = -1, drop_reply_type = -1, writes, flip_reads, lost_reads, read_status, lost_id, locked, router = 1, app_erased, jn_reads, net_state = -1, uart_opens, ver_asked, jn_dbm = 99, power_sent; unsigned long frames; const char *ver_text, *net_text, *queue_text;
static void reply(uint8_t type, uint8_t st, const uint8_t *d, int n) {
	uint8_t len = n + 3, chk = len ^ type ^ st; int i;
	jrx[rx_t++] = len; jrx[rx_t++] = type; jrx[rx_t++] = st;
	for (i = 0; i < n; i++) { jrx[rx_t++] = d[i]; chk ^= d[i]; }
	jrx[rx_t++] = chk; }
static void frame(void) {
	uint8_t t = fr[1], *d = fr + 2; int n = fr[0] - 2; uint8_t chk = 0; int i;
	for (i = 0; i < fr[0] + 1; i++) chk ^= fr[i];
	if (chk) { printf("  [mock] Pruefsumme falsch\n"); return; }
	if (!in_bl || baud != 38400) return;
	if (t == drop_reply_type) return;
	uint32_t a = d[0] | d[1] << 8 | d[2] << 16 | (uint32_t)d[3] << 24;
	switch (t) {
	case 0x32: if (lost_id) { lost_id--; return; } { uint8_t id[8] = { 0x10, 0x00, 0xb6, 0x86, 0, 0, 0, 0 }; reply(0x33, 0, id, 8); break; }
	case 0x25: { uint8_t f[2] = { 0xcc, 0xee }; reply(0x26, 0, f, 2); break; }
	case 0x1F: if (a == 0x01001510) { uint8_t c[4] = { 0xff, 0xff, 0xff, locked ? 0xde : 0xfe }; reply(0x20, 0, c, 4); break; } { uint8_t m[16] = { 0x00, 0x15, 0x8d, 0, 1, 2, 3, 4 }; reply(0x20, 0, m, d[4]); break; }
	case 0x2C: reply(0x2D, d[0] == 8 ? 0 : 0xff, NULL, 0); break;
	case 0x07: memset(jf, 0xff, sizeof jf); reply(0x08, 0, NULL, 0); break;
	case 0x36: if (locked) { reply(0x37, 0xf7, NULL, 0); break; } ee_erased = d[0]; if (net_state > 0) net_state = 0; reply(0x37, 0, NULL, 0); break;
	case 0x09: if (writes++ == bad_write_at) { reply(0x0A, 0, NULL, 0); break; }  /* claims ok, writes nothing */
		for (i = 0; i < n - 4; i++) jf[a + i] &= d[4 + i]; reply(0x0A, 0, NULL, 0); break;
	case 0x0B: jn_reads++; { int l = d[4] | d[5] << 8; if (lost_reads) { lost_reads--; return; } if (locked) { jrx[rx_t++] = 131; jrx[rx_t++] = 0x0C; jrx[rx_t++] = 0xf7; return; } if (read_status) { reply(0x0C, read_status, NULL, 0); break; }
		reply(0x0C, 0, jf + a, l); if (flip_reads) { flip_reads--; jrx[rx_t - 9] ^= 4; } break; }
	default: reply(t + 1, 0xff, NULL, 0); } }
static void text(const char *s) { while (*s) jrx[rx_t++] = *s++; }
/* laufende Router-Firmware: serielle Befehle wie in app_serial_commands.c */
static void app_byte(uint8_t c) { static uint8_t h[8]; static int n = -1, esc; if (c == 1) { n = 0; esc = 0; return; } if (n < 0) return;
	if (c == 3) { if (n == 6 && !(h[0] | h[2]) && h[3] == 1 && h[1] == 11 && !(h[1] ^ h[3] ^ h[4] ^ h[5]) && jn_dbm < 99) { char a[20]; jn_dbm = (int8_t)h[5] > 10 ? 10 : (int8_t)h[5]; power_sent++; snprintf(a, sizeof a, "Power: %+03d dBm", jn_dbm); text(a); } else if (n == 5 && !(h[0] | h[2] | h[3]) && h[1] == h[4]) { if (h[1] == 0x12) { text("Erase PDM......."); app_erased++; net_state = net_state < 0 ? -1 : 0; } else if (h[1] == 9 && net_state >= 0) { static const char *const t[] = { "Network: searching", "Network: joined 15", "Network: rejoining" }; text(net_state == 1 && net_text ? net_text : t[net_state]); if (jn_dbm < 99) { char a[20]; snprintf(a, sizeof a, ", %+03d dBm", jn_dbm); text(a); } } else if (h[1] == 12 && frames) { char a[24]; snprintf(a, sizeof a, "Counter: %010lu", frames); text(a); } else if (h[1] == 13 && queue_text) text(queue_text); else if (h[1] == 10 && ver_text) { ver_asked++; text(ver_text); } else { ver_asked += h[1] == 10; text("Unknown command."); } } n = -1; return; }
	if (c == 2) { esc = 1; return; } if (esc) { c ^= 0x10; esc = 0; } if (n < 6) h[n++] = c; else n = -1; }
int uart_drv_init(int id, int m) { return 0; }
mdev_t *uart_drv_open(int id, uint32_t b) { baud = b; uart_opens++; fr_n = 0; return &udev; }
int uart_drv_close(mdev_t *d) { baud = 0; return 0; }
uint32_t uart_drv_read(mdev_t *d, uint8_t *b, uint32_t n) { uint32_t c = 0; while (c < n && rx_h < rx_t) b[c++] = jrx[rx_h++]; if (rx_h == rx_t) rx_h = rx_t = 0; return c; }
uint32_t uart_drv_write(mdev_t *d, const uint8_t *b, uint32_t n) { if (!in_bl) { for (uint32_t i = 0; i < n; i++) if (baud == 115200 && router && !hung) app_byte(b[i]); return n; } for (uint32_t i = 0; i < n; i++) { fr[fr_n++] = b[i]; if (fr_n >= 2 && fr_n == fr[0] + 1) { frame(); fr_n = 0; } } return n; }
void GPIO_PinMuxFun(int p, int f) {} void GPIO_SetPinDir(int p, int d) {}
void GPIO_WritePinOutput(int p, int l) { if (p == 1 && !pins[1] && l) { in_bl = !pins[0]; resets++; hung = !in_bl && hangs > 0; hangs -= hung; if (jn_dbm < 99) jn_dbm = 10; rx_h = rx_t = 0; } pins[p] = l; }
