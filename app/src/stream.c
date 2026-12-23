/* Sound from the network: speech (TTS) and other audio from Home Assistant.
 *
 * Home Assistant converts everything to the format announced in api.c (WAV,
 * 22050 Hz, mono, 16 bit) and serves it over HTTP or HTTPS (tls.c). One thread
 * loads it into a ring buffer of 1.5 s (allocated once, then kept), the audio
 * thread plays from there.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <bearssl.h>
#include "dgw.h"
#include "tls.h"

#define RING 32768u		/* samples, power of 2, 1.5 s */
#define START_AT (SND_RATE / 2)	/* buffered before the sound starts */
#define AGAIN_AT (SND_RATE / 3)	/* and after the buffer ran empty */
#define WAIT_MS 30000		/* longest wait for data: TTS can be slow */

static int16_t *ring;		/* from the heap, the static RAM is too small */
static uint32_t ring_len;
static volatile uint32_t wr, rd;	/* count up forever, modulo ring_len */
static volatile int eof, playing, filling;

static os_semaphore_t sem;
static os_mutex_t req_mutex;
static struct { char url[STREAM_URL]; uint32_t peer; int announce; } next, cur;
static volatile int cancel;	/* stop, or something new to play */
static volatile int state;
static volatile int have_next;
static char job_url[CFG_URL];
static uint32_t job_peer;
static volatile int job;	/* STREAM_LOOK and so on, 0 = nothing */
static int started_up;

static char last[144] = "noch nichts abgespielt";	/* for the web page */
static uint32_t st_bytes, st_empty;

/* ---- reading side, called by the audio thread ---- */

/* n samples, silence while the buffer is empty; -1 = the end */
int stream_read(int16_t *out, int n)
{
	uint32_t have = wr - rd, i;

	if (cancel || (eof && !have))
		return -1;
	if (filling && !eof && have < AGAIN_AT) {
		memset(out, 0, n * 2);
		return 0;
	}
	filling = 0;
	if (have < (uint32_t)n && !eof) {
		filling = 1;
		st_empty++;
	}
	if (have > (uint32_t)n)
		have = n;
	for (i = 0; i < have; i++)
		out[i] = ring[(rd + i) % ring_len];
	memset(out + have, 0, (n - have) * 2);
	rd += have;
	return 0;
}

/* the audio thread is done with the stream, for whatever reason */
void stream_closed(void)
{
	playing = 0;
}

/* ---- HTTP ---- */

static uint8_t nbuf[1460];
static int npos, nlen, sock;
static struct tls *tls;	/* NULL = plain HTTP */
static int chunked, left;	/* bytes left in the chunk, -1 = to the end */
static int speech;		/* the server is Home Assistant */
#define MOVED 2048		/* the addresses at GitHub have about 900 */
static char *moved;		/* where the file is instead, from the heap */

static int fail(const char *why)
{
	snprintf(last, sizeof(last), "Fehler: %s", why);
	return -1;
}

/* waits for data or room to write, 0 = ready */
static int wait_sock(int s, int write, int ms)
{
	uint32_t t0 = os_ticks_to_msec(os_ticks_get());

	while (!cancel) {
		struct timeval tv = { 0, 200000 };
		fd_set f;
		int r;

		FD_ZERO(&f);
		FD_SET(s, &f);
		r = lwip_select(s + 1, write ? NULL : &f, write ? &f : NULL,
				NULL, &tv);
		if (r < 0)
			return -1;
		if (r > 0)
			return 0;
		if (os_ticks_to_msec(os_ticks_get()) - t0 > (uint32_t)ms)
			return -1;
	}
	return -1;
}

/* the encrypted bytes for tls.c */
static int tls_rd(uint8_t *b, int n)
{
	if (wait_sock(sock, 0, WAIT_MS) < 0)
		return -1;
	rnd_add(n);
	n = lwip_recv(sock, b, n, 0);
	return n > 0 ? n : -1;
}

static int tls_wr(uint8_t *b, int n)
{
	if (wait_sock(sock, 1, 6000) < 0)
		return -1;
	n = lwip_send(sock, b, n, 0);
	return n > 0 ? n : -1;
}

/* more bytes into nbuf, 0 = connection closed */
static int more(void)
{
	npos = nlen = 0;
	if (tls) {
		nlen = tls_read(tls, nbuf, sizeof(nbuf));
		if (nlen >= 0)
			return nlen;
		nlen = 0;
		return -1;
	}
	if (wait_sock(sock, 0, WAIT_MS) < 0)
		return -1;
	nlen = lwip_recv(sock, nbuf, sizeof(nbuf), 0);
	if (nlen < 0)
		nlen = 0;
	return nlen;
}

static int getch(void)
{
	if (npos >= nlen && more() <= 0)
		return -1;
	return nbuf[npos++];
}

/* one line without the line end, cut if it is too long */
static int get_line(char *o, int ol)
{
	int n = 0, c;

	while ((c = getch()) >= 0 && c != '\n')
		if (c != '\r' && n < ol - 1)
			o[n++] = c;
	o[n] = 0;
	return c < 0 ? -1 : n;
}

/* body bytes that are ready: length, 0 = the end */
static int body(const uint8_t **p)
{
	static char line[20];
	int n;

	if (chunked && left == 0) {
		if (get_line(line, sizeof(line)) < 0)
			return -1;
		if (!line[0] && get_line(line, sizeof(line)) < 0)
			return -1;	/* the empty line ends the last chunk */
		left = strtol(line, NULL, 16);
		if (left <= 0) {
			left = 0;
			chunked = 2;	/* finished */
			return 0;
		}
	}
	if (chunked == 2 || left == 0)
		return 0;
	if (npos >= nlen) {
		n = more();
		if (n < 0 || (n == 0 && left > 0))
			return -1;	/* cut off in the middle */
		if (n == 0)
			return 0;
	}
	n = nlen - npos;
	if (left > 0 && n > left)
		n = left;
	*p = nbuf + npos;
	npos += n;
	if (left > 0)
		left -= n;
	return n;
}

/* copies n bytes of the body, o = NULL skips them */
static int body_copy(uint8_t *o, uint32_t n, const uint8_t **p, int *have)
{
	while (n) {
		uint32_t k;

		if (*have <= 0 && (*have = body(p)) <= 0)
			return -1;
		k = (uint32_t)*have < n ? (uint32_t)*have : n;
		if (o) {
			memcpy(o, *p, k);
			o += k;
		}
		*p += k;
		*have -= k;
		n -= k;
	}
	return 0;
}

static void hang_up(void)
{
	if (tls)
		tls_close(tls);
	tls = NULL;
	if (sock >= 0)
		lwip_close(sock);
	sock = -1;
}

/* name of the header line in lower case, returns its value */
static char *header(char *line)
{
	char *p = line;

	for (; *p && *p != ':'; p++)
		*p |= 0x20;
	while (*p == ':' || *p == ' ')
		p++;
	return p;
}

static int fail_host(const char *what, const char *host)
{
	static char why[sizeof(last)];

	snprintf(why, sizeof(why), what, host);
	return fail(why);
}

static int no_server(const char *host, int port)
{
	char at[90];

	if (!speech)
		return fail_host("%s ist nicht erreichbar", host);
	snprintf(at, sizeof(at), "%s:%d", host, port);
	return fail_host("Home Assistant ist unter %s nicht erreichbar", at);
}

/* the header after a 301, 302 ... */
static int read_moved(void)
{
	char *p;
	int n;

	if (!moved && !(moved = os_mem_alloc(MOVED)))
		return fail("zu wenig Speicher");
	while ((n = get_line(moved, MOVED)) > 0) {
		p = header(moved);
		if (strncmp(moved, "location:", 9))
			continue;
		if (n == MOVED - 1)
			return fail("Adresse zu lang");
		memmove(moved, p, strlen(p) + 1);
		return 1;
	}
	return fail("Weiterleitung ohne Adresse");
}

/* Where to connect to: as the address says, or to Home Assistant at the address
 * its own connection comes from, with the port of the address or the usual one */
enum { AS_SAID, SAME_PORT, USUAL_PORT, WAYS };
#define HA_PORT 8123

/* 0 = the body comes, 1 = the file is where "moved" says, -1 = error */
static int request(const char *url, uint32_t peer, int way)
{
	static char host[80], line[160];
	struct sockaddr_in sa;
	const char *p, *slash;
	char *rq, *colon;
	int n, code, https, port, nb = 1;
	int len;

	https = !strncmp(url, "https://", 8);
	if (!https && strncmp(url, "http://", 7))
		return fail("Adresse beginnt nicht mit http:// oder https://");
	for (p = url; *p; p++)
		if ((uint8_t)*p <= ' ' || *p == 0x7f)
			return fail("Adresse enth\303\244lt ein Leer- oder Steuerzeichen");
	url += https ? 8 : 7;
	port = https ? 443 : 80;
	slash = strchr(url, '/');
	n = slash ? slash - url : (int)strlen(url);
	if (n <= 0 || n >= (int)sizeof(host))
		return fail("Adresse ungueltig");
	memcpy(host, url, n);
	host[n] = 0;
	p = strrchr(host, '@');
	if (p)
		return fail("Adresse mit Anmeldung geht nicht");
	colon = strchr(host, ':');
	if (colon) {
		port = atoi(colon + 1);
		*colon = 0;
	}

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);
	n = strlen(host);
	if (way != AS_SAID) {
		sa.sin_addr.s_addr = peer;
		if (way == USUAL_PORT)
			sa.sin_port = htons(HA_PORT);
	} else if (!inet_aton(host, &sa.sin_addr)) {
		struct hostent *he = NULL;

		/* .local names are not in the DNS. They mean Home Assistant
		 * itself, whose address is known from its connection. */
		if (n < 6 || strcmp(host + n - 6, ".local"))
			he = lwip_gethostbyname(host);
		if (he && he->h_addr_list[0])
			memcpy(&sa.sin_addr, he->h_addr_list[0], 4);
		else if (peer)
			sa.sin_addr.s_addr = peer;
		else
			return fail_host("Name %s nicht gefunden", host);
	}

	sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return fail("keine Verbindung frei");
	lwip_ioctl(sock, FIONBIO, &nb);	/* so a dead server cannot block */
	lwip_connect(sock, (struct sockaddr *)&sa, sizeof(sa));
	if (wait_sock(sock, 1, 6000) < 0)
		return no_server(host, port);
	nb = 0;
	lwip_ioctl(sock, FIONBIO, &nb);
	if (https) {
		tls = tls_open(host, tls_rd, tls_wr, &n);
		if (!tls) {
			if (!n)
				return fail("zu wenig Speicher");
			if (n == BR_ERR_RECV_FATAL_ALERT +
			    BR_ALERT_PROTOCOL_VERSION)
				return speech ?
					fail("Home Assistant erlaubt nur TLS 1.3, "
					     "dort Profil Intermediate v6 "
					     "waehlen") :
					fail_host("%s erlaubt nur TLS 1.3", host);
			snprintf(line, sizeof(line), "https-Verbindung zu %s "
				 "scheitert (Code %d)", speech ?
				 "Home Assistant" : host, n);
			return fail(line);
		}
	}
	/* the address can be long, "url" is not needed after this */
	len = strlen(url) + 160;
	rq = os_mem_alloc(len);
	if (!rq)
		return fail("zu wenig Speicher");
	if (colon)
		*colon = ':';
	n = snprintf(rq, len, "GET %s HTTP/1.1\r\nHost: %s\r\n"
		     "User-Agent: DGNWG02LM/" DGW_VERSION "\r\n"
		     "Connection: close\r\n\r\n", slash ? slash : "/", host);
	if (colon)
		*colon = 0;
	len = tls ? tls_write(tls, (uint8_t *)rq, n) : lwip_send(sock, rq, n, 0);
	os_mem_free(rq);
	if (len != n)
		return no_server(host, port);

	npos = nlen = 0;
	chunked = 0;
	left = -1;
	if (get_line(line, sizeof(line)) < 0)
		return fail("keine Antwort");
	p = strchr(line, ' ');
	code = p ? atoi(p + 1) : 0;
	if (code == 301 || code == 302 || code == 303 || code == 307 ||
	    code == 308)
		return read_moved();
	while ((n = get_line(line, sizeof(line))) > 0) {
		p = header(line);
		if (!strncmp(line, "content-length:", 15))
			left = atoi(p);
		else if (!strncmp(line, "transfer-encoding:", 18) &&
			 strstr(p, "chunked"))
			chunked = 1;
	}
	if (n < 0)
		return fail("Antwort unvollstaendig");
	if (code != 200) {
		snprintf(line, sizeof(line), "%s antwortet mit %d",
			 speech ? "Home Assistant" : host, code);
		return fail(line);
	}
	if (chunked)
		left = 0;
	return 0;
}

/* With https Home Assistant names its external address for the sound, and many
 * routers do not let anybody in the house use that one. */
static int ask(const char *url, uint32_t peer)
{
	static int good;	/* the way that has worked last */
	static char why[sizeof(last)];
	int i, rc, way;

	if (!speech || !peer || !strstr(url, "/api/"))
		return request(url, peer, AS_SAID);
	for (i = 0; i < WAYS && !cancel; i++) {
		way = (good + i) % WAYS;
		rc = request(url, peer, way);
		if (rc >= 0) {
			good = way;
			strcpy(last, "ok");
			return rc;
		}
		hang_up();
		if (!i || way == AS_SAID)
			strcpy(why, last);
	}
	if (i)
		strcpy(last, why);
	return -1;
}

/* goes on to where the server says, 0 = the body comes */
static int open_url(const char *url, uint32_t peer)
{
	int n, rc;

	for (n = 0; (rc = ask(url, peer)) == 1; n++) {
		if (n == 4)
			return fail("zu viele Weiterleitungen");
		hang_up();
		url = moved;
	}
	return rc;
}

static uint32_t le(const uint8_t *b, int n)
{
	uint32_t v = 0;

	while (n--)
		v = v << 8 | b[n];
	return v;
}

/* reads up to the samples, *size = their bytes */
static int wav_header(const uint8_t **p, int *have, uint32_t *size)
{
	uint8_t h[16];
	int fmt = 0;

	if (body_copy(h, 12, p, have) < 0)
		return fail("Home Assistant liefert keinen Ton, siehe dessen Protokoll");
	if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
		return fail("keine WAV-Daten");
	while (body_copy(h, 8, p, have) == 0) {
		uint32_t n = le(h + 4, 4);

		if (!memcmp(h, "data", 4)) {
			/* ffmpeg does not know the length of a stream */
			*size = n;
			return fmt ? 0 : fail("WAV ohne Format");
		}
		if (n > 100000)
			break;
		if (!memcmp(h, "fmt ", 4)) {
			if (n < 16 || body_copy(h, 16, p, have) < 0)
				break;
			if ((le(h, 2) != 1 && le(h, 2) != 0xfffe) ||
			    le(h + 2, 2) != 1 || le(h + 4, 4) != SND_RATE ||
			    le(h + 14, 2) != 16)
				return fail("falsches Tonformat");
			fmt = 1;
			n -= 16;
		}
		if (body_copy(NULL, n + (n & 1), p, have) < 0)
			break;
	}
	return fail("WAV-Daten beschaedigt");
}

static void start_audio(void)
{
	playing = 1;
	filling = 0;
	audio_stream(cur.announce);
	ha_state_changed();
}

static int load(void)
{
	const uint8_t *p = NULL;
	int have = 0, odd = -1, started = 0;
	uint32_t size = 0;

	for (ring_len = ring ? ring_len : RING; !ring && ring_len > START_AT;
	     ring_len /= 2)
		if ((ring = os_mem_alloc(ring_len * sizeof(*ring))) != NULL)
			break;
	if (!ring)
		return fail("zu wenig Speicher");
	if (open_url(cur.url, cur.peer) < 0 || wav_header(&p, &have, &size) < 0)
		return -1;
	while (size) {
		if (have <= 0) {
			have = body(&p);
			if (have < 0 && !cancel)
				fail("Verbindung unterbrochen");
			if (have <= 0)
				break;
		}
		while (have > 0 && size) {
			if (cancel || (started && !playing))
				return 0;
			if (wr - rd >= ring_len) {	/* full, only once it plays */
				os_thread_sleep(os_msec_to_ticks(20));
				continue;
			}
			if (odd < 0) {
				odd = *p++;
			} else {
				ring[wr % ring_len] = (int16_t)(odd | *p++ << 8);
				wr++;
				odd = -1;
			}
			have--;
			size--;
			st_bytes++;
		}
		if (!started && wr - rd >= START_AT) {
			start_audio();
			started = 1;
		}
	}
	eof = 1;
	if (!started && wr != rd && !cancel) {
		start_audio();
		started = 1;
	}
	return started ? 0 : cancel ? 0 : have < 0 ? -1 : fail("leere Datei");
}

static void done(void)
{
	hang_up();
	if (moved)
		os_mem_free(moved);
	moved = NULL;
}

/* download for update.c */
static void run_job(void)
{
	static char url[CFG_URL], keep[sizeof(last)];
	const char *why = "";
	const uint8_t *p;
	uint32_t peer;
	int what, install, n, rc;

	os_mutex_get(&req_mutex, OS_WAIT_FOREVER);
	what = job;
	install = what == STREAM_INSTALL;
	strcpy(url, job_url);
	peer = job_peer;
	job = 0;
	if (install)
		have_next = 0;	/* sound has to wait for the next time */
	if (!have_next)
		cancel = 0;
	os_mutex_put(&req_mutex);
	strcpy(keep, last);	/* that one is about the speech */
	sock = -1;
	speech = 0;
	if (what == STREAM_WHERE) {
		rc = request(url, peer, AS_SAID);
		update_moved(rc == 1 ? moved : "");
		why = rc >= 0 ? NULL : cancel ? "" : last;
	} else if (open_url(url, peer) < 0) {
		why = cancel ? "" : last;
	} else if (update_open(install, chunked ? -1 : left) == 0) {
		while ((n = body(&p)) > 0)
			if ((rc = update_data(p, n)) != 0)
				break;
		if (n == 0 || (n > 0 && rc > 0))
			why = NULL;
		else if (n < 0 && !cancel)
			why = "Verbindung unterbrochen";
	}
	done();
	update_close(install, why);
	strcpy(last, keep);
}

static void stream_main(os_thread_arg_t arg)
{
	int rc;

	while (1) {
		os_semaphore_get(&sem, OS_WAIT_FOREVER);
		os_mutex_get(&req_mutex, OS_WAIT_FOREVER);
		cur = next;
		rc = have_next;
		have_next = 0;
		cancel = 0;
		os_mutex_put(&req_mutex);
		if (!rc) {
			state = STREAM_IDLE;
			if (job)
				run_job();
			continue;
		}
		wr = rd = 0;	/* the audio thread does not read any more */
		eof = 0;
		st_bytes = st_empty = 0;
		sock = -1;
		speech = 1;
		state = cur.announce ? STREAM_ANNOUNCE : STREAM_PLAY;
		snprintf(last, sizeof(last), "ok");
		ha_state_changed();
		rc = load();
		done();
		eof = 1;
		while (playing)
			os_thread_sleep(os_msec_to_ticks(20));
		wmprintf("[stream] %s, %lu Bytes, %lu x Puffer leer\r\n", last,
			 (unsigned long)st_bytes, (unsigned long)st_empty);
		if (!have_next)
			state = STREAM_IDLE;
		ha_state_changed();
		if (job)
			os_semaphore_put(&sem);	/* comes next */
	}
}

/* ---- control ---- */

/* once, before anything uses the thread */
void stream_init(void)
{
	static os_thread_t thread;
	static os_thread_stack_define(stack, 8192);	/* TLS */

	if (!started_up) {
		if (os_mutex_create(&req_mutex, "stream", OS_MUTEX_INHERIT) !=
		    WM_SUCCESS ||
		    os_semaphore_create(&sem, "stream") != WM_SUCCESS)
			return;
		os_semaphore_get(&sem, OS_NO_WAIT);
		os_thread_create(&thread, "stream", stream_main, NULL, &stack,
				 OS_PRIO_2);
		started_up = 1;
	}
}

/* peer: address of Home Assistant, 0 = unknown */
void stream_play(const char *url, int announce, uint32_t peer)
{
	if (!started_up || update_busy())
		return;		/* nothing may interrupt an installation */
	os_mutex_get(&req_mutex, OS_WAIT_FOREVER);
	strncpy(next.url, url, sizeof(next.url) - 1);
	next.announce = announce;
	next.peer = peer;
	have_next = 1;
	cancel = 1;		/* ends what is running */
	os_mutex_put(&req_mutex);
	os_semaphore_put(&sem);
}

/* loads a file for update.c */
void stream_update(const char *url, int what, uint32_t peer)
{
	if (!started_up) {
		update_close(what == STREAM_INSTALL, "noch nicht bereit");
		return;
	}
	os_mutex_get(&req_mutex, OS_WAIT_FOREVER);
	strncpy(job_url, url, sizeof(job_url) - 1);
	job_peer = peer;
	job = what;
	if (what == STREAM_INSTALL)
		cancel = 1;	/* ends what is playing */
	os_mutex_put(&req_mutex);
	os_semaphore_put(&sem);
}

void stream_stop(void)
{
	if (!started_up || update_busy())
		return;
	os_mutex_get(&req_mutex, OS_WAIT_FOREVER);
	cancel = 1;
	have_next = 0;
	os_mutex_put(&req_mutex);
}

int stream_state(void)
{
	return state;
}

const char *stream_last(void)
{
	return last;
}

int stream_diag(char *o, int ol)
{
	return snprintf(o, ol, "[Netzton]\nZustand %d, zuletzt: %s\n%lu Bytes, "
			"%lu x Puffer leer\n", state, last,
			(unsigned long)st_bytes, (unsigned long)st_empty);
}
