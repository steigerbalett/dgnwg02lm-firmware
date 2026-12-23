/* Updates from Home Assistant: the firmware of the gateway and the one of its
 * Zigbee chip lie as files on a web server, usually Home Assistant itself
 * (config/www/dgw.bin = /local/dgw.bin). The gateway looks there after the start
 * and every six hours, reads the version in the file and shows it as an update.
 * It installs only when asked to.
 *
 * update_step() starts every job, one at a time. The download runs in the thread
 * of stream.c, which has the stack for TLS. The files are checked and written by
 * ota.c and jn5169.c, as when they come from the web page.
 */
#include <string.h>
#include <stdio.h>
#include "dgw.h"

#define FIRST_MS (2 * 60 * 1000)
#define EVERY_MS (6 * 60 * 60 * 1000)
#define RETRY_MS (30 * 60 * 1000)
#define TRIES 5			/* while the Zigbee chip is without a firmware */
#define TRY_MS (20 * 1000)

static struct {
	char latest[16];	/* "" = not known */
	char result[160];
	volatile int asked;	/* look now */
	uint32_t next_at;
} at[UPD_N] = { { .result = "noch nicht gesucht" },
		{ .result = "noch nicht gesucht" } };

static volatile int job = -1;		/* what stream.c is busy with, -1 = nothing */
static volatile int installing = -1;	/* wanted or running, -1 = nothing */
static volatile int waiting;		/* it has not started yet */
static volatile int percent;
static uint32_t peer;
static int began, tries;	/* for the Zigbee chip */

const char *update_url(int what)
{
	return what == UPD_ZIGBEE ? cfg.upd_zb : cfg.upd_url;
}

/* ---- the version in the file ----
 * gateway: "DGNWG02LM Firmware 1.2.3", also "1.2.3-test4"
 * Zigbee: "Version: 26.10.0.2", and somewhere the name of the router firmware.
 * The first letter of these texts is nowhere else in them. */

static const char *const key[UPD_N] = { "DGNWG02LM Firmware ", "Version: " };
static const char *const mark[UPD_N] = { "", "lumi.gw_router." };
static const uint8_t jn_head[4] = { 0x0f, 0x03, 0x00, 0x0b };
static struct { int at, n, m, pos; char v[16]; } scan;

static void scan_start(void)
{
	memset(&scan, 0, sizeof(scan));
}

static void scan_version(const uint8_t *d, int n)
{
	const char *k = key[job];

	for (; n > 0 && scan.at >= 0; n--, d++) {
		if (k[scan.at]) {
			if (*d == k[scan.at])
				scan.at++;
			else
				scan.at = *d == k[0];
			continue;
		}
		if (((*d >= '0' && *d <= '9') || (scan.n &&
		      (*d == '.' || *d == '-' || (*d >= 'a' && *d <= 'z')))) &&
		    scan.n < (int)sizeof(scan.v) - 1) {
			scan.v[scan.n++] = *d;
		} else if (scan.n >= 5) {
			scan.v[scan.n] = 0;
			scan.at = -1;	/* found */
		} else {	/* the text without a version after it */
			scan.at = *d == k[0];
			scan.n = 0;
		}
	}
}

static int scan_found(void)
{
	return scan.at < 0 && !mark[job][scan.m];
}

/* 0 = go on, 1 = enough */
static int scan_data(const uint8_t *d, int n)
{
	const char *m = mark[job];
	int i;

	for (i = 0; job == UPD_ZIGBEE && scan.pos < 4 && i < n; i++)
		if (d[i] != jn_head[scan.pos++])
			return 1;
	scan_version(d, n);
	for (i = 0; i < n && m[scan.m]; i++)
		scan.m = d[i] == m[scan.m] ? scan.m + 1 : d[i] == m[0];
	return scan_found();
}

/* ---- what the others want to know ---- */

/* a Zigbee chip after a failed update: older than everything */
const char *update_installed(int what)
{
	return what == UPD_GW ? DGW_VERSION :
	       jn_empty() ? "0" : jn_version();
}

int update_available(int what)
{
	const char *have = update_installed(what);

	return at[what].latest[0] && have[0] && ver_newer(at[what].latest, have);
}

const char *update_latest(int what)
{
	return update_available(what) ? at[what].latest : update_installed(what);
}

const char *update_result(int what)
{
	return at[what].result;
}

int update_percent(int what)
{
	return installing == what ? percent : -1;
}

int update_busy(void)
{
	return installing >= 0;
}

/* ---- called by stream.c, in its thread ---- */

static uint32_t total, got;
static int inst;		/* ota.c or jn5169.c waits for data */

static void stop_writing(void)
{
	if (inst && job == UPD_ZIGBEE)
		jn_flash_abort();
	else if (inst)
		ota_abort();
	inst = 0;
}

/* size = bytes of the file, -1 = the server does not tell */
int update_open(int install, int size)
{
	char *msg = at[job].result;
	int len = sizeof(at[job].result);

	scan_start();
	inst = 0;
	got = percent = 0;
	total = size > 0 ? size : 0;
	if (!install)
		return 0;
	if (size <= 0) {
		snprintf(msg, len,
			 "Der Server nennt die Dateigr\303\266\303\237e nicht");
		return -1;
	}
	/* fails while the web page is writing, that one goes on */
	if ((job == UPD_ZIGBEE ? jn_flash_begin(size, 0, msg, len) :
	     ota_begin(size, msg, len)) < 0)
		return -1;
	inst = began = 1;
	return 0;
}

/* 0 = go on, 1 = enough, -1 = error */
int update_data(const uint8_t *d, int n)
{
	char *msg = at[job].result;
	int len = sizeof(at[job].result), p, rc;

	if (!inst)
		return scan_data(d, n);
	rc = job == UPD_ZIGBEE ? jn_flash_data(d, n, msg, len) :
				 ota_data(d, n, msg, len);
	if (rc < 0) {
		stop_writing();
		return -1;
	}
	got += n;
	p = got / (total / 100 + 1);
	if (p / 5 != percent / 5) {
		percent = p;
		ha_state_changed();
	}
	return 0;
}

static void look_end(const char *why)
{
	if (why && !why[0]) {
		at[job].asked = 1;	/* something to play came first */
	} else if (scan_found()) {
		strcpy(at[job].latest, scan.v);
		snprintf(at[job].result, sizeof(at[job].result),
			 "Version %s gefunden", scan.v);
	} else if (!why) {
		snprintf(at[job].result, sizeof(at[job].result), "%s",
			 job == UPD_ZIGBEE ? "Die Datei ist keine Router-"
			 "Firmware ab Version 26.10.0.2" :
			 "Die Datei ist keine Firmware f\303\274r das DGNWG02LM");
	}
}

/* why: NULL = everything read, else what went wrong, "" = result has it */
void update_close(int install, const char *why)
{
	char *msg = at[job].result;
	int len = sizeof(at[job].result), ok = 0;

	if (why && why[0])
		snprintf(msg, len, "%s", why);
	if (!install) {
		look_end(why);
	} else {
		if (inst && !why) {
			inst = 0;
			ok = (job == UPD_ZIGBEE ? jn_flash_end(msg, len) :
			      ota_end(msg, len)) == 0;
		}
		stop_writing();
		wmprintf("[update] %s\r\n", msg);
		if (ok && job == UPD_GW) {
			restart_note(WHY_UPDATE);
			reboot_later(2000);
			percent = 100;
			led_status(0);
			ha_state_changed();
			return;		/* stays busy until the restart */
		}
		if (job == UPD_ZIGBEE && began && jn_empty() &&
		    ++tries < TRIES) {	/* it cannot stay like this */
			reboot_hold = 1;
			os_thread_sleep(os_msec_to_ticks(TRY_MS));
			stream_update(update_url(job), 1, peer);
			return;
		}
		reboot_hold = 0;
		installing = -1;
		led_status(0);
	}
	if (!install)
		wmprintf("[update] %s\r\n", msg);
	job = -1;
	ha_state_changed();
}

/* ---- control ---- */

void update_peer(uint32_t ip)
{
	peer = ip;
}

void update_check(int what)
{
	if (update_url(what)[0] && installing != what)
		at[what].asked = 1;
}

void update_install(int what)
{
	if (!update_url(what)[0] || update_busy() || rebooting)
		return;
	percent = tries = began = 0;
	waiting = 1;
	installing = what;
	led_status(2);
	ha_state_changed();
}

/* another address in the settings */
void update_changed(int what)
{
	at[what].latest[0] = 0;
	strcpy(at[what].result, "noch nicht gesucht");
	at[what].asked = 1;
}

static void start(int what, int install)
{
	job = what;
	stream_update(update_url(what), install, peer);
}

/* once per second, from guard.c */
void update_step(uint32_t now)
{
	int i;

	if (job >= 0)
		return;
	if (update_busy()) {
		if (waiting) {
			waiting = 0;
			start(installing, 1);
		}
		return;
	}
	for (i = 0; i < UPD_N; i++) {
		if (!update_url(i)[0])
			continue;
		if (!at[i].next_at)
			at[i].next_at = (now + FIRST_MS) | 1;
		if (!at[i].asked && (int32_t)(now - at[i].next_at) < 0)
			continue;
		if (stream_state() != STREAM_IDLE)
			return;		/* the speech first */
		at[i].asked = 0;
		at[i].next_at = (now + (at[i].latest[0] ? EVERY_MS :
					RETRY_MS)) | 1;
		start(i, 0);
		return;
	}
}
