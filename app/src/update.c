/* Updates from the network, for the gateway and for the Zigbee chip. They come from
 * the releases on GitHub: once a day the gateway asks which one is the newest. Every
 * certificate is accepted (tls.c), so anybody on the way could answer. That is why a
 * firmware from there needs the signature of the project (sign.c) and has to be newer.
 *
 * With an address in the settings the file lies on another web server, usually Home
 * Assistant itself (config/www/dgw.bin = /local/dgw.bin). There the gateway looks
 * every six hours. Which version a file is it reads in the file, only that of the
 * gateway on GitHub is known from the name of the release. It installs only when asked
 * to.
 *
 * update_step() starts every job, one at a time. The download runs in the thread
 * of stream.c, which has the stack for TLS. The files are checked and written by
 * ota.c and jn5169.c, as when they come from the web page. ota.c writes into the bank
 * that is not running. The Zigbee chip has only one place, so its firmware is written
 * when all of it is here and in order.
 */
#include <string.h>
#include <stdio.h>
#include "dgw.h"
#ifdef DGW_SIGN_KEY
#include DGW_SIGN_KEY		/* sign_key[65] */
#endif

#define FIRST_MS (2 * 60 * 1000)
#define EVERY_MS (6 * 60 * 60 * 1000)
#define RETRY_MS (30 * 60 * 1000)
#define GIT_EVERY_MS (24 * 60 * 60 * 1000)
#define GIT_RETRY_MS (2 * 60 * 60 * 1000)
#define TRIES 5			/* while the Zigbee chip is without a firmware */
#define TRY_MS (20 * 1000)
#define ZB_MAX (256 * 1024)	/* for a while in the RAM */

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
static int git;			/* the job is about GitHub */
static volatile int moved;	/* the address has changed meanwhile */
static uint32_t peer;
static uint8_t *img;		/* for the Zigbee chip */
static int erase;		/* its settings too */

/* ---- GitHub, only with the key for the signature ---- */

#ifdef DGW_SIGN_KEY
#define RELEASES "https://github.com/" DGW_REPO "/releases/"

static int from_git(int what)
{
	return cfg.upd_git && !(what == UPD_GW ? cfg.upd_url : cfg.upd_zb)[0];
}

const char *update_repo(void)
{
	return DGW_REPO;
}
#else
#define RELEASES ""
static const uint8_t sign_key[1];

static int from_git(int what)
{
	return 0;
}

const char *update_repo(void)
{
	return "";
}
#endif

/* For the gateway any file of the newest release will do: the answer is its address,
 * and there the version is in it. */
const char *update_url(int what)
{
	if (what == UPD_ZIGBEE)
		return from_git(what) ? RELEASES "latest/download/" ZB_FILE :
		       cfg.upd_zb;
	return from_git(what) ? RELEASES "latest/download/SHA256SUMS.txt" :
	       cfg.upd_url;
}

const char *update_notes(int what)
{
	static char url[CFG_URL];

	if (what != UPD_GW || !from_git(what) || !update_available(what))
		return "";
	snprintf(url, sizeof(url), RELEASES "tag/v%s", at[what].latest);
	return url;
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

/* ".../releases/download/v1.2.3/..." or ".../releases/tag/v1.2.3" */
void update_moved(const char *to)
{
	const char *p = strstr(to, "/releases/");

	scan_start();
	p = p ? strstr(p, "/v") : NULL;
	for (p = p ? p + 2 : ""; ((*p >= '0' && *p <= '9') ||
	     (scan.n && (*p == '.' || *p == '-' || (*p >= 'a' && *p <= 'z')))) &&
	     scan.n < (int)sizeof(scan.v) - 1; p++)
		scan.v[scan.n++] = *p;
	if (scan.n >= 5 && (!*p || *p == '/'))
		scan.at = -1;	/* found */
}

/* ---- what the others want to know ---- */

/* a Zigbee chip after a failed update: older than everything */
const char *update_installed(int what)
{
	return what == UPD_GW ? DGW_VERSION :
	       jn_empty() ? "0" : jn_version();
}

/* a Zigbee chip that does not tell its version has another firmware or a very old one */
int update_available(int what)
{
	const char *have = update_installed(what);

	return at[what].latest[0] &&
	       (!have[0] || ver_newer(at[what].latest, have));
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
static int inst;		/* ota.c or img waits for data */

static void stop_writing(void)
{
	if (inst && job == UPD_GW)
		ota_abort();
	inst = 0;
	if (img)
		os_mem_free(img);
	img = NULL;
}

static void progress(uint32_t done)
{
	int p = done / (total / 100 + 1);

	if (p / 5 != percent / 5) {
		percent = p;
		ha_state_changed();
	}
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
	if (job == UPD_ZIGBEE) {
		img = size <= ZB_MAX ? os_mem_alloc(size) : NULL;
		if (!img) {
			snprintf(msg, len, "zu wenig Speicher");
			return -1;
		}
	} else {
		/* fails while the web page is writing, that one goes on */
		if (ota_begin(size, msg, len) < 0)
			return -1;
		if (git)
			ota_need(sign_key);
	}
	inst = 1;
	return 0;
}

/* 0 = go on, 1 = enough, -1 = error */
int update_data(const uint8_t *d, int n)
{
	char *msg = at[job].result;
	int len = sizeof(at[job].result);

	if (!inst)
		return scan_data(d, n);
	if (job == UPD_ZIGBEE) {
		if (n > (int)(total - got))
			n = total - got;
		memcpy(img + got, d, n);
		got += n;
		return 0;
	}
	if (git)
		scan_version(d, n);
	if (ota_data(d, n, msg, len) < 0) {
		stop_writing();
		return -1;
	}
	got += n;
	progress(got);
	return 0;
}

static const char no_router[] =
	"Die Datei ist keine Router-Firmware ab Version 26.10.0.2";
static const char not_newer[] = "Die Datei von GitHub ist nicht neuer";

static void look_end(const char *why)
{
	if (moved) {
		;		/* update_changed() has asked again */
	} else if (why && !why[0]) {
		at[job].asked = 1;	/* something to play came first */
	} else if (scan_found()) {
		strcpy(at[job].latest, scan.v);
		snprintf(at[job].result, sizeof(at[job].result),
			 "Version %s gefunden", scan.v);
	} else if (!why) {
		snprintf(at[job].result, sizeof(at[job].result), "%s",
			 job == UPD_ZIGBEE ? no_router :
			 git ? "GitHub nennt keine Version" :
			 "Die Datei ist keine Firmware f\303\274r das DGNWG02LM");
	}
}

static int read_img(uint8_t *b, uint32_t n, uint32_t from)
{
	memcpy(b, img + from, n);
	return 0;
}

/* before anything is erased */
static int zb_check(char *msg, int len)
{
	const char *have = update_installed(UPD_ZIGBEE);
	int rc;

	if (git) {
		rc = sign_check(total, read_img, sign_key);
		if (rc != SIGN_OK) {
			snprintf(msg, len, "%s", sign_text(rc));
			return -1;
		}
		total -= SIGN_TRAILER;
	}
	scan_start();
	scan_data(img, total);
	if (!scan_found()) {
		snprintf(msg, len, "%s", no_router);
		return -1;
	}
	if (git && have[0] && !ver_newer(scan.v, have)) {
		snprintf(msg, len, "%s", not_newer);
		return -1;
	}
	return 0;
}

static int zb_write(char *msg, int len)
{
	uint32_t a, n;

	/* fails while the web page is using the chip */
	if (jn_flash_begin(total, erase, msg, len) < 0)
		return -1;
	for (a = 0; a < total; a += n) {
		n = total - a < 512 ? total - a : 512;
		if (jn_flash_data(img + a, n, msg, len) < 0) {
			jn_flash_abort();
			return -1;
		}
		progress(a + n);
	}
	return jn_flash_end(msg, len);
}

/* the chip cannot stay without a firmware */
static int zb_install(char *msg, int len)
{
	int i, rc;

	for (i = 1; (rc = zb_write(msg, len)) < 0 && jn_empty() && i < TRIES;
	     i++) {
		wmprintf("[update] %s\r\n", msg);
		reboot_hold = 1;
		os_thread_sleep(os_msec_to_ticks(TRY_MS));
	}
	reboot_hold = 0;
	return rc;
}

/* everything is there, 0 = and in order */
static int finish(char *msg, int len)
{
	if (job == UPD_ZIGBEE)
		return zb_check(msg, len) < 0 ? -1 : zb_install(msg, len);
	/* also an old firmware has a signature */
	if (git && (!scan_found() || !ver_newer(scan.v, DGW_VERSION))) {
		snprintf(msg, len, "%s", not_newer);
		ota_abort();
		return -1;
	}
	return ota_end(msg, len);
}

/* why: NULL = everything read, else what went wrong, "" = result has it */
void update_close(int install, const char *why)
{
	char *msg = at[job].result;
	int len = sizeof(at[job].result), ok = 0;

	if (why && why[0] && (install || !moved))
		snprintf(msg, len, "%s", why);
	if (!install) {
		look_end(why);
	} else {
		if (inst && !why) {
			inst = 0;
			ok = finish(msg, len) == 0;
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

/* eeprom: a new Zigbee chip needs its settings erased, it forgets its network then */
void update_install(int what, int eeprom)
{
	if (!update_url(what)[0] || update_busy() || rebooting ||
	    (from_git(what) && !update_available(what)))
		return;
	percent = 0;
	erase = eeprom;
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
	moved |= job == what;
}

static void start(int what, int install)
{
	static char url[CFG_URL];

	moved = 0;
	git = from_git(what);
	job = what;
	if (!git || what == UPD_ZIGBEE) {
		stream_update(update_url(what), install ? STREAM_INSTALL :
			      STREAM_LOOK, git ? 0 : peer);
	} else if (!install) {
		stream_update(update_url(what), STREAM_WHERE, 0);
	} else {
		snprintf(url, sizeof(url), RELEASES "download/v%s/dgw-%s.bin",
			 at[what].latest, at[what].latest);
		stream_update(url, STREAM_INSTALL, 0);
	}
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
		if (from_git(i))
			at[i].next_at = now + (at[i].latest[0] ? GIT_EVERY_MS :
					       GIT_RETRY_MS);
		else
			at[i].next_at = now + (at[i].latest[0] ? EVERY_MS :
					       RETRY_MS);
		at[i].next_at |= 1;
		start(i, 0);
		return;
	}
}
