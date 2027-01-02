/* NXP JN5169 (Zigbee) control and flashing through its ROM bootloader.
 * Wiring on the board:
 *   UART1 GPIO13 (TX) / GPIO14 (RX), GPIO1 = JN RESETN, GPIO0 = JN SPIMISO
 *   bootloader: 38400 baud, GPIO0 low, reset low 200 ms, release,
 *   wait 1 s, GPIO0 high.
 * Protocol: NXP JN516x ROM bootloader (application note JN-AN-1003),
 * the same requests as jn5169_flash.py uses.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <mdev_uart.h>
#include <mdev_pinmux.h>
#include "dgw.h"

#define JN_BOOT  GPIO_0
#define JN_RESET GPIO_1
#define BLOCK 128

static mdev_t *uart;
static int uart_baud;
volatile int jn_busy;
static int bl_status;		/* status of the last read (0 ok, <0 transport) */
static uint32_t bl_id;		/* chip id of the last contact */
static int bl_lock;		/* chip is configured against reading */

static void ms(int t);
static void settle(void);

/* One thread at a time, from its first to its last step: the web pages, the
 * question once a minute and the update from Home Assistant come from different
 * threads. The questions are over quickly, so it is worth waiting a little. */
static int lock(char *msg, int msglen)
{
	int i;

	for (i = 0; __sync_lock_test_and_set(&jn_busy, 1); i++) {
		if (i == 10) {
			snprintf(msg, msglen, "JN5169 ist beschaeftigt");
			return -1;
		}
		ms(50);
	}
	return 0;
}

/* the same for everybody who needs the chip to run */
static int take(char *msg, int msglen)
{
	if (!cfg.zb_on) {
		snprintf(msg, msglen, "Der Zigbee-Chip ist ausgeschaltet");
		return -1;
	}
	return lock(msg, msglen);
}

/* The driver keeps a mutex while the serial line is open, and only the thread
 * that has opened it may close it. So it is never left open for the next one. */
static void release(void)
{
	if (uart) {
		uart_drv_close(uart);
		uart = NULL;
	}
	settle();
	jn_busy = 0;
}

static void pin_out(int pin, int level)
{
	GPIO_SetPinDir(pin, GPIO_OUTPUT);
	GPIO_WritePinOutput(pin, level ? GPIO_IO_HIGH : GPIO_IO_LOW);
}

static void ms(int t)
{
	os_thread_sleep(os_msec_to_ticks(t));
}

static uint32_t mute_since;	/* no answer since then, 0 = it answers */

static void jn_run(void)
{
	pin_out(JN_BOOT, 1);
	pin_out(JN_RESET, 0);
	ms(200);
	pin_out(JN_RESET, 1);
	mute_since = os_ticks_to_msec(os_ticks_get()) | 1;
}

/* First thing after power-on. The chip has started by itself then, with any level
 * at its boot pin. Without this jn_init() would break it off somewhere in its
 * start, perhaps while it writes to its EEPROM. */
void jn_hold(void)
{
	GPIO_PinMuxFun(JN_BOOT, GPIO0_GPIO0);
	GPIO_PinMuxFun(JN_RESET, GPIO1_GPIO1);
	pin_out(JN_BOOT, 1);
	pin_out(JN_RESET, 0);
}

void jn_init(void)
{
	uart_drv_init(UART1_ID, UART_8BIT);
	if (cfg.zb_on)
		jn_run();
	settle();
}

static void bl_flush(void);

static int uart_at(int baud)
{
	if (uart && uart_baud != baud) {
		uart_drv_close(uart);
		uart = NULL;
	}
	if (!uart)
		uart = uart_drv_open(UART1_ID, baud);
	uart_baud = baud;
	return uart ? 0 : -1;
}

static int bl_enter(void)
{
	if (uart_at(38400) < 0)
		return -1;
	pin_out(JN_BOOT, 0);
	pin_out(JN_RESET, 0);
	ms(200);
	pin_out(JN_RESET, 1);
	ms(1000);
	pin_out(JN_BOOT, 1);
	bl_flush();
	return 0;
}

static void bl_flush(void)
{
	uint8_t b[16];

	while ((int)uart_drv_read(uart, b, sizeof(b)) > 0)
		;
}

static void bl_leave(void)
{
	if (uart) {
		uart_drv_close(uart);
		uart = NULL;
	}
	jn_run();
}

static int read_n(uint8_t *buf, int n, int timeout_ms)
{
	int got = 0;
	uint32_t t0 = os_ticks_to_msec(os_ticks_get());

	while (got < n) {
		int r = uart_drv_read(uart, buf + got, n - got);
		if (r > 0) {
			got += r;
			continue;
		}
		if (os_ticks_to_msec(os_ticks_get()) - t0 > (uint32_t)timeout_ms)
			return got;
		os_thread_sleep(1);
	}
	return got;
}

/* ---- the last requests, for the diagnosis page ---- */
#define TRACE 12
static struct trace {
	uint8_t type, len, head[6];
	int16_t rc, got;
	uint32_t arg, ms;
} trc[TRACE];
static unsigned trc_n;

/* returns status byte (0 = ok), <0 on transport error; data -> out */
static int bl_xfer(uint8_t type, const uint8_t *data, int len, uint8_t expect,
		   uint8_t *out, int outlen, int *outn, int timeout_ms,
		   struct trace *t)
{
	uint8_t hdr[2], body[260], chk;
	int i, n, got;

	if (len > 250)
		return -10;
	hdr[0] = (uint8_t)(len + 2);
	hdr[1] = type;
	chk = hdr[0] ^ hdr[1];
	for (i = 0; i < len; i++)
		chk ^= data[i];
	uart_drv_write(uart, hdr, 2);
	if (len)
		uart_drv_write(uart, data, len);
	uart_drv_write(uart, &chk, 1);

	if (read_n(hdr, 1, timeout_ms) != 1)
		return -1;
	n = hdr[0];
	t->len = hdr[0];
	got = read_n(body, n, 500);
	t->got = got;
	memcpy(t->head, body, got > 6 ? 6 : got);
	if (n < 3 || got != n)
		return -2;
	chk = hdr[0];
	for (i = 0; i < n; i++)
		chk ^= body[i];
	if (chk)
		return -4;	/* damaged on the serial line */
	if (body[0] != expect)
		return -3;
	/* body: type, status, data..., checksum */
	if (outn)
		*outn = 0;
	if (out && n > 3) {
		int dn = n - 3;
		if (dn > outlen)
			dn = outlen;
		memcpy(out, body + 2, dn);
		if (outn)
			*outn = dn;
	}
	return body[1];
}

static int bl_call(uint8_t type, const uint8_t *data, int len, uint8_t expect,
		   uint8_t *out, int outlen, int *outn, int timeout_ms)
{
	static struct trace last;	/* repeated good reads use one line */
	struct trace *t;
	uint32_t t0 = os_ticks_to_msec(os_ticks_get());
	int rc;

	memset(&last, 0, sizeof(last));
	last.type = type;
	if (len >= 4)
		last.arg = data[0] | data[1] << 8 | data[2] << 16 |
			   (uint32_t)data[3] << 24;
	rc = bl_xfer(type, data, len, expect, out, outlen, outn, timeout_ms,
		     &last);
	last.rc = rc;
	last.ms = os_ticks_to_msec(os_ticks_get()) - t0;
	t = &trc[(trc_n + TRACE - 1) % TRACE];
	if (!(trc_n && rc == 0 && t->rc == 0 && t->type == type &&
	      (type == 0x0B || type == 0x09)))
		t = &trc[trc_n++ % TRACE];
	*t = last;
	return rc;
}

/* status codes of the ROM bootloader */
static const char *bl_text(int st)
{
	switch (st) {
	case -1: return "keine Antwort";
	case -2: return "Antwort unvollstaendig";
	case -3: return "falscher Antworttyp";
	case -4: return "Antwort gestoert";
	case 0xff: return "nicht unterstuetzt";
	case 0xfe: return "Schreibfehler";
	case 0xfd: return "ungueltige Antwort";
	case 0xfc: return "Pruefsumme falsch";
	case 0xf9: return "Lesefehler";
	case 0xf7: return "Zugriff gesperrt";
	default: return st > 0 ? "vom Chip abgelehnt" : "Fehler";
	}
}

/* Customer settings of the chip (one-time programmable, 0x01001510).
 * CRP level 1 = "Flash read disabled", erasing and writing still work
 * (JN-UG-3099, 2.2.2). Bits 5:4 of the last byte hold the level, 11 = open:
 * seen on a chip that refuses reading (0xde). Only counts as long as no read
 * has worked, so a wrong guess about the bits does no harm. */
#define JN_CUSTOMER 0x01001510

static int bl_ram(uint32_t addr, uint8_t *out, int len);

/* starts the bootloader and identifies the chip, up to 3 attempts */
static int bl_connect(char *msg, int msglen)
{
	uint8_t d[8];
	int n = 0, st = -1, try;

	bl_id = 0;
	bl_lock = 0;
	for (try = 0; try < 3; try++) {
		if (bl_enter() < 0) {
			snprintf(msg, msglen, "UART1 nicht verfuegbar");
			return -1;
		}
		st = bl_call(0x32, NULL, 0, 0x33, d, sizeof(d), &n, 1000);
		if (st == 0 && n >= 4)
			break;
	}
	if (st != 0 || n < 4) {
		snprintf(msg, msglen, "Zigbee-Chip meldet sich nicht im "
			 "Programmiermodus: %s (Code %d)", bl_text(st), st);
		return -1;
	}
	bl_id = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) |
		((uint32_t)d[2] << 8) | d[3];
	if ((bl_id & 0x3ff000) != 0xb000) {
		snprintf(msg, msglen, "unerwartete Chip-ID 0x%08lx",
			 (unsigned long)bl_id);
		return -1;
	}
	if (bl_ram(JN_CUSTOMER, d, 4) == 0)
		bl_lock = (d[3] & 0x30) != 0x30;
	return 0;
}

static int bl_ram(uint32_t addr, uint8_t *out, int len)
{
	uint8_t a[6] = { addr, addr >> 8, addr >> 16, addr >> 24, len, 0 };
	int n = 0;

	memset(out, 0, len);
	return bl_call(0x1F, a, 6, 0x20, out, len, &n, 1000) == 0 && n == len ?
	       0 : -1;
}

static int bl_read(uint32_t addr, uint8_t *buf, int len)
{
	uint8_t a[6] = { addr, addr >> 8, addr >> 16, addr >> 24, len, len >> 8 };
	int n = 0, try;

	for (try = 0; try < 3; try++) {
		bl_status = bl_call(0x0B, a, 6, 0x0C, buf, len, &n, 1000);
		if (bl_status == 0 && n == len) {
			bl_lock = 0;	/* it can be read after all */
			return 0;
		}
		if (bl_status > 0 || bl_lock)
			break;		/* refused by the chip, no line error */
		ms(50);
		bl_flush();
	}
	return -1;
}

static int bl_write(uint32_t addr, const uint8_t *buf, int len)
{
	uint8_t d[4 + BLOCK];

	d[0] = addr;
	d[1] = addr >> 8;
	d[2] = addr >> 16;
	d[3] = addr >> 24;
	memcpy(d + 4, buf, len);
	return bl_call(0x09, d, 4 + len, 0x0A, NULL, 0, NULL, 3000) == 0 ? 0 : -1;
}

/* a failed read that no repetition can cure */
static int bl_refused(void)
{
	return bl_status > 0 || bl_lock;
}

/* ---- running router firmware ----
 * LumiRouter takes the serial commands of jntool at 115200 baud:
 * 0x01, escaped (type[2], length[2], checksum, data), 0x03; it answers in text.
 * An unknown command is answered too, that shows that the router runs. */
#define APP_NET   0x09	/* since zigbee/0003.patch, "Network: joined 15",
			 * since zigbee/0005.patch also ", +10 dBm",
			 * since zigbee/0007.patch also ", ack 00": so many
			 * times in a row the coordinator has not answered */
#define ACK_MINUTES 4	/* between two of them */
#define ACK_LOST 2	/* one may get lost */
#define APP_VER   0x0A	/* since zigbee/0004.patch, "Version: 26.10.0.2" */
#define APP_POWER 0x0B	/* since zigbee/0006.patch, sets the transmit power to
			 * the byte with it, "Power: +10 dBm" */
#define POWER_SINCE "26.10.0.4"
#define APP_COUNT 0x0C	/* since zigbee/0009.patch, "Counter: 0001062345" */
#define APP_QUEUE 0x0D	/* since zigbee/0011.patch,
			 * "Queue: max 02, over 00000, lost 00000" */
#define APP_PING  0x10
#define APP_ERASE 0x12	/* since zigbee/0009.patch the counter stays */

/* one command, with a byte of data or NULL; the answer goes to rx, "" = none */
static int app_send(uint8_t cmd, const int8_t *data, char *rx, int size,
		    int timeout_ms)
{
	uint8_t f[14], body[6] = { 0, cmd, 0, 0, cmd };	/* last = checksum */
	int n = 0, i, got, len = 5;

	if (data) {
		body[3] = 1;
		body[len++] = (uint8_t)*data;
		body[4] ^= 1 ^ body[5];
	}
	f[n++] = 0x01;
	for (i = 0; i < len; i++) {
		if (body[i] < 0x10) {
			f[n++] = 0x02;
			f[n++] = body[i] ^ 0x10;
		} else {
			f[n++] = body[i];
		}
	}
	f[n++] = 0x03;
	rx[0] = 0;
	if (uart_at(115200) < 0)
		return -1;
	bl_flush();
	uart_drv_write(uart, f, n);
	got = read_n((uint8_t *)rx, size - 1, timeout_ms);
	for (i = 0; i < got; i++)	/* start-up output may hold 0 */
		if (!rx[i])
			rx[i] = ' ';
	rx[got] = 0;
	return 0;
}

static int app_ask(uint8_t cmd, char *rx, int size, int timeout_ms)
{
	return app_send(cmd, NULL, rx, size, timeout_ms);
}

static int app_cmd(uint8_t cmd, const char *expect)
{
	char rx[80];
	int try;

	for (try = 0; try < 5; try++) {	/* the router needs time to start */
		ms(600);
		if (app_ask(cmd, rx, sizeof(rx), 400) < 0)
			return -1;
		if (strstr(rx, expect))
			return 0;
	}
	return -1;
}

static char version[16];		/* "" = not known */
static char version_text[40] = "nicht erkannt";
static volatile int joined = -1, joined_ch, silent;
static volatile int power, power_known;	/* dBm */
static volatile int quiet = -1;
static volatile int hurry;	/* 1 = jn_poll() asks at once */
static volatile unsigned changes;
static volatile int empty;	/* erased, and no complete firmware since then */

/* ---- a router that stays silent ----
 * Seen after power-on: no answer until somebody restarted the chip by hand. So
 * the gateway does that itself, but only a few times until the next answer: a
 * chip without a firmware that knows the commands will never give one. */
#define REVIVE_MAX 3
#define REVIVE_MS 15000		/* silent for so long, then twice, four times */
static int tries;		/* since the last answer */
static int revived, revived_bl;	/* since the start, last one in the bootloader */
static uint32_t first_answer;	/* ms after the start */

/* 1 = no answer, but the gateway will still restart the chip */
int jn_reviving(void)
{
	return mute_since && tries < REVIVE_MAX && !empty;
}

static void answered(void)
{
	if (!first_answer)
		first_answer = os_ticks_to_msec(os_ticks_get()) | 1;
	if (tries)
		wmprintf("[jn] Die Router-Firmware antwortet wieder\r\n");
	mute_since = 0;
	tries = 0;
}

static void not_answered(void)
{
	uint32_t now = os_ticks_to_msec(os_ticks_get()) | 1;
	uint8_t id[8];

	if (!mute_since)
		mute_since = now;
	if (!jn_reviving() || silent < 2 ||	/* one may get lost */
	    now - mute_since < (uint32_t)REVIVE_MS << tries)
		return;
	/* for the diagnosis: does it wait in the bootloader? */
	revived_bl = 0;
	if (uart_at(38400) == 0) {
		bl_flush();
		revived_bl = bl_call(0x32, NULL, 0, 0x33, id, sizeof(id), NULL,
				     300) == 0;
	}
	revived++;
	tries++;
	wmprintf("[jn] Keine Antwort seit %lu s, Neustart %d von %d, "
		 "Programmiermodus %d\r\n",
		 (unsigned long)(now - mute_since) / 1000, tries, REVIVE_MAX,
		 revived_bl);
	bl_leave();
}

static void set_version(const char *v)
{
	if (!strcmp(v, version))
		return;
	snprintf(version, sizeof(version), "%s", v);
	/* for people, with a hint if there is a newer one */
	snprintf(version_text, sizeof(version_text), "%s%s",
		 v[0] ? v : "nicht erkannt",
		 !v[0] || ver_newer(v, JN_NEWEST) ? "" :
		 ver_newer(JN_NEWEST, v) ? ", neuer ist " JN_NEWEST :
		 " (aktuell)");
	changes++;
}

static void set_net(int j, int ch)
{
	if (j == joined && ch == joined_ch)
		return;
	joined = j;
	joined_ch = ch;
	changes++;
}

const char *jn_version(void)
{
	return version;
}

const char *jn_version_text(void)
{
	return cfg.zb_on ? version_text : "ausgeschaltet";
}

/* 1 = writing a firmware has failed, there is none on the chip now */
int jn_empty(void)
{
	return empty;
}

/* in a Zigbee network? 1 yes, 0 no, -1 not known */
int jn_joined(int *channel)
{
	*channel = joined_ch;
	return joined;
}

int jn_quiet(void)
{
	return quiet;
}

static void set_quiet(int minutes)
{
	if (minutes == quiet)
		return;
	if (minutes > 0 && quiet <= 0)
		wmprintf("[jn] Der Koordinator antwortet dem Router nicht\r\n");
	else if (!minutes && quiet > 0)
		wmprintf("[jn] Der Koordinator antwortet dem Router wieder\r\n");
	quiet = minutes;
	changes++;
}

int jn_power(int *dbm)
{
	*dbm = power;
	return power_known;
}

static void set_power(int known, int dbm)
{
	if (known == power_known && (!known || dbm == power))
		return;
	power = dbm;
	power_known = known;
	changes++;
}

int jn_power_can(void)
{
	return power_known && version[0] && !ver_newer(POWER_SINCE, version);
}

void jn_power_set(int dbm)
{
	cfg_set_zb_dbm(dbm);
	hurry = 1;
}

/* goes up with every change of these */
unsigned jn_changes(void)
{
	return changes;
}

/* ---- switched off ----
 * The chip is kept in reset: its program does not run, so nothing is sent or
 * received. It keeps its firmware and its network. Whoever has the chip calls
 * this at the end, so a change during an update of its firmware has to wait. */
static int held;

static void settle(void)
{
	if (held == !cfg.zb_on)
		return;
	held = !cfg.zb_on;
	wmprintf("[jn] Zigbee-Chip %sgeschaltet\r\n", held ? "aus" : "ein");
	if (held) {
		pin_out(JN_BOOT, 1);
		pin_out(JN_RESET, 0);
		mute_since = 0;
	} else {
		jn_run();
	}
	set_net(-1, 0);
	set_quiet(-1);
	set_power(0, 0);
	set_version("");
	silent = 0;
	tries = 0;
	hurry = 1;
	changes++;
}

void jn_set_on(int on)
{
	char msg[40];

	cfg_set_zb_on(on);
	if (!lock(msg, sizeof(msg)))
		release();
}

/* for Home Assistant, when the web pages have nothing to do */
void jn_poll(void)
{
	static uint32_t last;
	uint32_t now = os_ticks_to_msec(os_ticks_get());
	int ch;

	uint32_t pause = version[0] && !silent ? 60000 : 20000;

	if (!version[0] && jn_reviving())	/* the gateway has just started */
		pause = 5000;
	if (jn_busy || !cfg.zb_on || (!hurry && last && now - last < pause))
		return;
	hurry = 0;
	last = now | 1;
	jn_net(&ch);
}

/* The answers of the older ones show which one it is: 26.10.0.1 knows the state
 * of the network but not its version, 26.10.0 neither of them. */
static void find_version(int knows_net)
{
	char rx[40], *p;
	size_t n;

	if (version[0])
		return;
	if (!knows_net) {
		set_version("26.10.0");
		return;
	}
	if (app_ask(APP_VER, rx, sizeof(rx), 100) < 0)
		return;
	if (strstr(rx, "Unknown command")) {
		set_version("26.10.0.1");
		return;
	}
	p = strstr(rx, "Version: ");
	if (!p)
		return;
	p += 9;
	n = strspn(p, "0123456789.");
	if (n && n < sizeof(version)) {
		p[n] = 0;
		set_version(p);
	}
}

/* The router starts with +10 dBm every time, so it is told the setting whenever
 * its answer shows another value. */
static void want_power(void)
{
	int8_t dbm = cfg.zb_dbm;
	char rx[40], *p;

	if (!jn_power_can() || power == dbm ||
	    app_send(APP_POWER, &dbm, rx, sizeof(rx), 100) < 0)
		return;
	p = strstr(rx, "Power: ");
	if (p)
		set_power(1, atoi(p + 7));
}

/* Is the router in a network? "joined" (then with the channel), "search",
 * "rejoin" (its network is gone at the moment), "old" (runs, but does not know
 * the command), "none" (no answer), "busy", "off" (switched off) */
const char *jn_net(int *channel)
{
	const char *ret = "none";
	char rx[40], *p;
	int try, known = 0, dbm = 0, ack = -1;

	*channel = 0;
	if (take(rx, sizeof(rx)) < 0)
		return cfg.zb_on ? "busy" : "off";
	for (try = 0; try < 2 && !strcmp(ret, "none"); try++) {
		if (app_ask(APP_NET, rx, sizeof(rx), 100) < 0)
			break;
		p = strstr(rx, "Network: ");
		if (p && !strncmp(p + 9, "joined ", 7)) {
			*channel = atoi(p + 16);
			ret = "joined";
		} else if (p && !strncmp(p + 9, "search", 6)) {
			ret = "search";
		} else if (p && !strncmp(p + 9, "rejoin", 6)) {
			ret = "rejoin";
		} else if (strstr(rx, "Unknown command")) {
			ret = "old";
		}
		if (p && (p = strchr(p, ',')) && strstr(p, "dBm")) {
			dbm = atoi(p + 1);
			known = 1;
			p = strstr(p, "ack ");
			if (p && p[4] >= '0' && p[4] <= '9')
				ack = atoi(p + 4);
		}
	}
	if (strcmp(ret, "none")) {
		answered();
		silent = 0;
		set_power(known, dbm);
		find_version(strcmp(ret, "old") != 0);
		set_net(!strcmp(ret, "old") ? -1 : *channel != 0, *channel);
		if (!strcmp(version, "26.10.0.5"))	/* never sends its report */
			ack = -1;
		set_quiet(ack < ACK_LOST ? (ack < 0 ? -1 : 0) : ack * ACK_MINUTES);
		want_power();
	} else {
		if (silent < 3 && ++silent == 3) {	/* not just starting */
			if (joined >= 0)
				set_net(0, 0);
			set_power(0, 0);
			set_quiet(-1);
			set_version("");
		}
		not_answered();
	}
	release();
	return ret;
}

int jn_info(char *out, int outlen)
{
	uint8_t fid[4] = { 0 }, mac[8], cfg1[4];
	int n = 0, ok;

	if (take(out, outlen) < 0)
		return -1;
	ok = bl_connect(out, outlen);
	if (ok == 0) {
		bl_call(0x25, NULL, 0, 0x26, fid, sizeof(fid), &n, 1000);
		bl_ram(0x01001580, mac, 8);
		if (mac[0] == 0xff && mac[1] == 0xff)
			bl_ram(0x01001570, mac, 8);
		bl_ram(JN_CUSTOMER, cfg1, 4);
		snprintf(out, outlen,
			 "JN5169, Chip-ID 0x%08lx, Flash-ID %02x/%02x, MAC "
			 "%02x%02x%02x%02x%02x%02x%02x%02x, Auslesen %s "
			 "(%02x%02x%02x%02x)",
			 (unsigned long)bl_id, fid[0], fid[1], mac[0], mac[1],
			 mac[2], mac[3], mac[4], mac[5], mac[6], mac[7],
			 bl_lock ? "ab Werk gesperrt" : "erlaubt",
			 cfg1[0], cfg1[1], cfg1[2], cfg1[3]);
	}
	bl_leave();
	release();
	return ok;
}

/* text for the diagnosis page: the last requests, oldest first */
int jn_diag(char *o, int ol)
{
	unsigned i = trc_n > TRACE ? trc_n - TRACE : 0;
	int n = snprintf(o, ol, "[Zigbee-Chip]\n%sChip-ID %08lx, belegt %d, "
			 "Anfragen %u\n", held ? "ausgeschaltet\n" : "",
			 (unsigned long)bl_id, jn_busy, trc_n);
	char rx[48], *p = NULL;
	unsigned q[3];
	int queue = 0;

	if (!take(rx, sizeof(rx))) {
		if (!app_ask(APP_COUNT, rx, sizeof(rx), 100))
			p = strstr(rx, "Counter: ");
		if (p && n < ol - 80)	/* must never fall, not even by pairing */
			n += snprintf(o + n, ol - n, "Rahmenzaehler %lu\n",
				      strtoul(p + 9, NULL, 10));
		if (p && !app_ask(APP_QUEUE, rx, sizeof(rx), 100)) {
			p = strstr(rx, "Queue: ");
			queue = p && sscanf(p, "Queue: max %2u, over %5u, lost "
					    "%5u", &q[0], &q[1], &q[2]) == 3;
		}
		release();
	}
	if (queue && n < ol - 100)	/* of the events in the router */
		n += snprintf(o + n, ol - n, "Warteschlange: hoechstens %u von "
			      "24, %u mal mehr als 3, %u verworfen\n", q[0],
			      q[1], q[2]);
	if (first_answer && n < ol - 80)
		n += snprintf(o + n, ol - n, "erste Antwort nach %lu s\n",
			      (unsigned long)first_answer / 1000);
	if (revived && n < ol - 80)
		n += snprintf(o + n, ol - n, "%d mal neu gestartet, weil keine "
			      "Antwort kam%s\n", revived, revived_bl ?
			      ", zuletzt im Programmiermodus" : "");
	for (; i < trc_n && n < ol - 80; i++) {
		struct trace *t = &trc[i % TRACE];
		n += snprintf(o + n, ol - n, "%02x @%08lx: %d (%s), %d/%d Bytes, "
			      "%lu ms, %02x%02x%02x%02x%02x%02x\n", t->type,
			      (unsigned long)t->arg, t->rc,
			      t->rc ? bl_text(t->rc) : "ok", t->got, t->len,
			      (unsigned long)t->ms, t->head[0], t->head[1],
			      t->head[2], t->head[3], t->head[4], t->head[5]);
	}
	return n < ol ? n : ol - 1;
}

/* ---- streaming flash ---- */
static uint8_t blk[BLOCK];
static int blk_n;
static uint32_t wr_addr, body_len, crc_w;
static int hdr_n;
static uint8_t hdr[4];
static const uint8_t jn_hdr[4] = { 0x0f, 0x03, 0x00, 0x0b };
static int forget;	/* 0 keep the network, 1 erased, 2 still to erase */

static int bl_erase_eeprom(void)
{
	uint8_t one = 1;

	return bl_call(0x36, &one, 1, 0x37, NULL, 0, NULL, 10000);
}

/* connects and erases, once the start of the file has been checked */
static int jn_prepare(char *msg, int msglen)
{
	uint8_t sel[5] = { 8, 0, 0, 0, 0 };

	if (bl_connect(msg, msglen) < 0)
		return -1;
	if (forget) {
		/* before anything else: if the locked chip refuses this, the
		 * new router firmware erases its settings itself later */
		if (bl_erase_eeprom() != 0) {
			forget = 2;
			if (bl_connect(msg, msglen) < 0)
				return -1;
		}
	}
	if (bl_call(0x2C, sel, 5, 0x2D, NULL, 0, NULL, 3000) != 0) {
		snprintf(msg, msglen, "interner Flash nicht waehlbar");
		return -1;
	}
	empty = 1;
	if (bl_call(0x07, NULL, 0, 0x08, NULL, 0, NULL, 30000) != 0) {
		snprintf(msg, msglen, "Flash loeschen fehlgeschlagen");
		return -1;
	}
	return 0;
}

int jn_flash_begin(uint32_t total, int erase_eeprom, char *msg, int msglen)
{
	if (total < 8 || total > 0x80000 + 4) {
		snprintf(msg, msglen, "Groesse %lu passt nicht",
			 (unsigned long)total);
		return -1;
	}
	if (take(msg, msglen) < 0)
		return -1;
	reboot_hold = 1;	/* a restart now would leave half a firmware */
	set_version("");
	set_net(-1, 0);
	set_power(0, 0);
	forget = erase_eeprom != 0;
	blk_n = 0;
	wr_addr = 0;
	body_len = total - 4;
	crc_w = 0;
	hdr_n = 0;
	return 0;
}

static int flush_block(void)
{
	int i, allff = 1;

	for (i = 0; i < blk_n; i++)
		if (blk[i] != 0xff)
			allff = 0;
	if (!allff && bl_write(wr_addr, blk, blk_n) < 0)
		return -1;
	crc_w = crc32_mrvl(blk, blk_n, crc_w);
	wr_addr += blk_n;
	blk_n = 0;
	return 0;
}

int jn_flash_data(const uint8_t *data, uint32_t len, char *msg, int msglen)
{
	while (len) {
		if (hdr_n < 4) {
			hdr[hdr_n++] = *data++;
			len--;
			if (hdr_n == 4 && memcmp(hdr, jn_hdr, 4)) {
				snprintf(msg, msglen,
					 "kein JN5169-Image (Header %02x%02x%02x%02x)",
					 hdr[0], hdr[1], hdr[2], hdr[3]);
				return -1;
			}
			if (hdr_n == 4 && jn_prepare(msg, msglen) < 0)
				return -1;
			continue;
		}
		uint32_t n = BLOCK - blk_n;
		if (n > len)
			n = len;
		memcpy(blk + blk_n, data, n);
		blk_n += n;
		data += n;
		len -= n;
		if (blk_n == BLOCK && flush_block() < 0) {
			snprintf(msg, msglen, "Schreiben bei 0x%06lx fehlgeschlagen",
				 (unsigned long)wr_addr);
			return -1;
		}
	}
	return 0;
}

int jn_flash_end(char *msg, int msglen)
{
	uint32_t a, crc_r = 0;
	uint8_t buf[BLOCK];
	int ret = -1, started, l;

	if (blk_n && flush_block() < 0) {
		snprintf(msg, msglen, "Schreiben am Ende fehlgeschlagen");
		goto out;
	}
	if (wr_addr != body_len) {
		snprintf(msg, msglen, "nur %lu von %lu Bytes empfangen",
			 (unsigned long)wr_addr, (unsigned long)body_len);
		goto out;
	}
	for (a = 0; a < wr_addr; a += BLOCK) {
		int n = (wr_addr - a) > BLOCK ? BLOCK : (int)(wr_addr - a);
		if (bl_read(a, buf, n) < 0) {
			if (a == 0 && bl_refused()) {
				/* read protection: every block was
				 * acknowledged, more cannot be checked */
				snprintf(msg, msglen, "JN5169 geschrieben (%lu "
					 "Bytes, jeder Block bestaetigt, "
					 "Ruecklesen ist gesperrt)",
					 (unsigned long)wr_addr);
				ret = 0;
				goto out;
			}
			snprintf(msg, msglen, "Lesen bei 0x%06lx: %s (Code %d)",
				 (unsigned long)a, bl_text(bl_status), bl_status);
			goto out;
		}
		crc_r = crc32_mrvl(buf, n, crc_r);
	}
	if (crc_r != crc_w) {
		snprintf(msg, msglen, "Pruefung fehlgeschlagen (CRC)");
		goto out;
	}
	snprintf(msg, msglen, "JN5169 geschrieben und geprueft (%lu Bytes)",
		 (unsigned long)wr_addr);
	ret = 0;
out:
	bl_leave();
	if (ret == 0) {
		empty = 0;
		tries = 0;
		started = forget == 2 ? app_cmd(APP_ERASE, "Erase") == 0 :
			  app_cmd(APP_PING, "command") == 0;
		l = strlen(msg);
		snprintf(msg + l, msglen - l, "%s", started ?
			 ". Der Router laeuft" : forget == 2 ?
			 ". Altes Zigbee-Netz nicht geloescht" : "");
	}
	release();
	reboot_hold = 0;
	return ret;
}

/* ---- restart / forget the Zigbee network ---- */
int jn_restart(char *msg, int msglen)
{
	if (take(msg, msglen) < 0)
		return -1;
	jn_run();
	tries = 0;
	release();
	snprintf(msg, msglen, "Zigbee-Chip neu gestartet");
	return 0;
}

/* The router firmware looks for an open network as long as its EEPROM holds no
 * network. It is asked to forget its network itself, because it keeps the frame
 * counter then: other devices ignore a router that starts to count again. Only
 * if it does not answer, the bootloader erases the whole EEPROM. */
int jn_pair(char *msg, int msglen)
{
	int ret = -1, st = 0;

	if (take(msg, msglen) < 0)
		return -1;
	if (app_cmd(APP_ERASE, "Erase") == 0) {
		ret = 0;
	} else {
		if (bl_connect(msg, msglen) == 0) {
			st = bl_erase_eeprom();
			ret = st ? -1 : 0;
			if (st)
				snprintf(msg, msglen, "Altes Netz nicht "
					 "loeschbar: %s (Code %d), und die "
					 "Router-Firmware antwortet nicht",
					 bl_text(st), st);
		}
		bl_leave();
	}
	if (ret == 0)
		snprintf(msg, msglen, "Der Router sucht jetzt ein offenes "
			 "Zigbee-Netz");
	release();
	return ret;
}

/* only after jn_flash_begin() */
void jn_flash_abort(void)
{
	bl_leave();
	release();
	reboot_hold = 0;
}
