/* Room for firmwares of more than 600 KB.
 *
 * Next to the two banks there are areas nothing uses any more: "userdata" and "mcufw"
 * behind the first one, and the first place for own tones behind the second one. The
 * first firmware that does not fit makes the banks bigger, before it is written:
 *
 *              before                 after
 *   appfw A    0x00a000   600 KB      0x00a000  1024 KB
 *   userdata   0x0a0000    40 KB      -
 *   mcufw      0x0aa000   384 KB      -
 *   wififw     0x10a000, 0x13a000     the same, not used
 *   appfw B    0x16a000   600 KB      0x16a000  1024 KB
 *   musicfw    0x200000    14 MB      0x3c0000    12 MB
 *
 * The banks start where they always did, so the firmware that runs, the other one and the
 * tools for SWD do not notice. The other tones stay where they are as well. */
#include <string.h>
#include <stdio.h>
#include "dgw.h"
#include "table.h"

#define BANK_OLD 0x96000
#define ERASE 0x10000

static const struct move {
	char name[8];
	uint32_t start, size, new_start, new_size;	/* new_size 0 = away */
} moves[] = {
	{ "appfw", 0xa000, BANK_OLD, 0xa000, BANK_MAX },
	{ "userdata", 0xa0000, 0xa000, 0, 0 },
	{ "mcufw", 0xaa000, 0x60000, 0, 0 },
	{ "appfw", 0x16a000, BANK_OLD, 0x16a000, BANK_MAX },
	{ "musicfw", 0x200000, 8 * SND_ROOM, 0x200000 + SND_ROOM, 7 * SND_ROOM },
};
#define MOVES (int)(sizeof(moves) / sizeof(moves[0]))

static mdev_t *fl;

static struct table *t;		/* room for both copies */

/* reads both copies: the current one, or NULL */
static struct table *load(void)
{
	static const uint32_t at[2] = { TABLE_A, TABLE_B };
	struct table *best = NULL;
	int i;

	t = os_mem_alloc(2 * sizeof(*t));
	fl = flash_drv_open(0);
	if (!t || !fl)
		return NULL;
	for (i = 0; i < 2; i++)
		if (flash_drv_read(fl, (uint8_t *)&t[i], sizeof(*t), at[i]) ==
		    WM_SUCCESS && table_ok(&t[i]) &&
		    (!best || t[i].gen > best->gen))
			best = &t[i];
	return best;
}

/* writes the changed one over the older copy */
static int store(struct table *new)
{
	struct table *check = new == &t[0] ? &t[1] : &t[0];
	uint32_t to = new == &t[0] ? TABLE_B : TABLE_A, len = table_seal(new);
	uint8_t *d = (uint8_t *)new;

	if (flash_drv_erase(fl, to, TABLE_ROOM) != WM_SUCCESS ||
	    flash_drv_write(fl, d + TABLE_HEAD, len - TABLE_HEAD,
			    to + TABLE_HEAD) != WM_SUCCESS ||
	    flash_drv_read(fl, (uint8_t *)check, len, to) != WM_SUCCESS ||
	    memcmp((uint8_t *)check + TABLE_HEAD, d + TABLE_HEAD, len - TABLE_HEAD) ||
	    flash_drv_write(fl, d, TABLE_HEAD, to) != WM_SUCCESS ||
	    flash_drv_read(fl, (uint8_t *)check, len, to) != WM_SUCCESS ||
	    memcmp(check, d, len))
		return -1;
	return 0;
}

static void done(void)
{
	if (fl)
		flash_drv_close(fl);
	fl = NULL;
	if (t)
		os_mem_free(t);
	t = NULL;
}

/* the bank at this address starts from now on */
int layout_start(uint32_t bank)
{
	struct table *p = load();
	struct entry *e, *it = NULL;
	uint32_t max = 0;
	int rc = -1;

	for (e = p ? p->e : NULL; p && e < p->e + p->n; e++) {
		if (strncmp(e->name, "appfw", sizeof(e->name)))
			continue;
		if (e->gen > max)
			max = e->gen;
		if (e->start == bank)
			it = e;
	}
	if (it) {
		it->gen = max + 1;
		rc = store(p);
	}
	done();
	return rc;
}

/* the new table, -1 = this is not the flash of a DGNWG02LM as it should be */
static int change(struct table *p)
{
	int i, k, n = 0, seen = 0;

	for (i = 0; i < p->n; i++) {
		struct entry e = p->e[i];

		for (k = 0; k < MOVES; k++)
			if (!strncmp(e.name, moves[k].name, sizeof(e.name)) &&
			    e.start == moves[k].start && e.size == moves[k].size)
				break;
		if (k < MOVES) {
			seen |= 1 << k;
			if (!moves[k].new_size)
				continue;
			e.start = moves[k].new_start;
			e.size = moves[k].new_size;
		} else if ((e.start < 0xa000 + BANK_MAX && e.start + e.size > 0xa000) ||
			   (e.start < 0x16a000 + BANK_MAX &&
			    e.start + e.size > 0x16a000)) {
			return -1;	/* something else is there */
		}
		p->e[n++] = e;
	}
	p->n = n;
	return seen == (1 << MOVES) - 1 ? 0 : -1;
}

/* The SDK reads the table only once after the start, so its copy changes too. */
static void tell_sdk(void)
{
	struct partition_entry *e;
	short idx;
	int k;

	for (k = 0; k < MOVES; k++)
		for (idx = 0; moves[k].new_size &&
		     (e = part_get_layout_by_name(moves[k].name, &idx)); )
			if (e->start == moves[k].start) {
				e->start = moves[k].new_start;
				e->size = moves[k].new_size;
				break;
			}
}

static int tone_at(uint32_t at, struct snd_hdr *h)
{
	return flash_drv_read(fl, (uint8_t *)h, sizeof(*h), at) == WM_SUCCESS &&
	       h->magic == SND_MAGIC && h->bytes == ~h->not_bytes &&
	       h->bytes <= SND_ROOM - SND_DATA && h->name[0] &&
	       !h->name[SND_NAME - 1];
}

/* The first place for own tones goes away: its tone moves to a free one. */
static void save_tone(void)
{
	static uint8_t buf[512];
	struct snd_hdr h, other;
	uint32_t from = moves[MOVES - 1].start, to = 0, a, n, end;
	int i;

	if (!tone_at(from, &h))
		return;
	for (i = 7; i > 0; i--) {
		a = from + i * SND_ROOM;
		if (!tone_at(a, &other))
			to = a;
		else if (!strcmp(other.name, h.name))
			return;		/* the power went away after that last time */
	}
	if (!to) {
		wmprintf("[dgw] kein Platz mehr fuer den Ton %s\r\n", h.name);
		return;
	}
	end = SND_DATA + h.bytes;
	for (a = 0; a < end; a += ERASE) {
		if (flash_drv_erase(fl, to + a, ERASE) != WM_SUCCESS)
			return;
		alive_feed();
		os_thread_sleep(os_msec_to_ticks(10));
	}
	for (a = SND_DATA; a < end; a += n) {	/* passes every 64 KB */
		n = end - a < sizeof(buf) ? end - a : sizeof(buf);
		if (flash_drv_read(fl, buf, n, from + a) != WM_SUCCESS ||
		    flash_drv_write(fl, buf, n, to + a) != WM_SUCCESS)
			return;
		if (!(a & (ERASE - 1))) {
			alive_feed();
			os_thread_sleep(os_msec_to_ticks(1));
		}
	}
	/* the header last: only a complete tone is one */
	flash_drv_write(fl, (uint8_t *)&h, sizeof(h), to);
}

/* 0 = the banks are bigger now */
int layout_grow(char *msg, int msglen)
{
	struct table *p = load();
	int rc = -1;

	if (p && change(p) < 0) {
		snprintf(msg, msglen, "Unbekannte Aufteilung des Flash, eine so "
			 "gro\303\237e Firmware passt nicht");
	} else {
		if (p) {
			save_tone();
			rc = store(p);
		}
		snprintf(msg, msglen, rc ? "Die B\303\244nke lassen sich nicht "
			 "vergr\303\266\303\237ern" : "B\303\244nke vergr"
			 "\303\266\303\237ert");
	}
	done();
	if (!rc) {
		tell_sdk();
		wmprintf("[dgw] Baenke auf %d KB vergroessert\r\n",
			 BANK_MAX / 1024);
	}
	return rc;
}
