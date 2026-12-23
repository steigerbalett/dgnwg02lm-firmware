/* Own tones, stored in the partition "musicfw" (14 MB at 0x200000, or 12 MB behind the
 * bigger banks, see layout.c). A place has SND_ROOM bytes, so there are 8 or 7. It starts
 * with a header, the samples follow at SND_DATA:
 * mono, 16 bit little endian, SND_RATE Hz (the web page converts any file the
 * browser can play). The header is written last, so an interrupted upload
 * leaves a free place.
 */
#include <string.h>
#include <stdio.h>
#include "dgw.h"

#define ERASE 0x10000		/* erase unit */

struct own_tone own_tones[SND_SLOTS];

static mdev_t *fl;
static uint32_t base;
static int slots;		/* 0 = no partition */

static uint32_t slot_addr(int slot)
{
	return base + slot * SND_ROOM;
}

int snd_slots(void)
{
	return slots;
}

int snd_max_samples(void)
{
	return slots ? (SND_ROOM - SND_DATA) / 2 : 0;
}

void snd_init(void)
{
	struct partition_entry *p;
	struct snd_hdr h;
	flash_desc_t fd;
	short idx = 0;
	int i;

	slots = 0;
	memset(own_tones, 0, sizeof(own_tones));
	p = part_get_layout_by_name("musicfw", &idx);
	if (!p)
		return;
	part_to_flash_desc(p, &fd);
	if (fd.fl_start % ERASE)
		return;
	if (!fl)
		fl = flash_drv_open(fd.fl_dev);
	if (!fl)
		return;
	base = fd.fl_start;
	slots = fd.fl_size / SND_ROOM;
	if (slots > SND_SLOTS)
		slots = SND_SLOTS;
	for (i = 0; i < slots; i++) {
		if (flash_drv_read(fl, (uint8_t *)&h, sizeof(h),
				   slot_addr(i)) != WM_SUCCESS)
			continue;
		if (h.magic != SND_MAGIC || h.bytes != ~h.not_bytes ||
		    h.bytes < 2 || h.bytes > SND_ROOM - SND_DATA ||
		    !h.name[0] || h.name[SND_NAME - 1])
			continue;
		memcpy(own_tones[i].name, h.name, SND_NAME);
		own_tones[i].samples = h.bytes / 2;
	}
}

int snd_find(const char *name)
{
	int i;

	for (i = 0; i < SND_SLOTS; i++)
		if (own_tones[i].samples && !strcmp(name, own_tones[i].name))
			return i;
	return -1;
}

int snd_read(int slot, uint32_t pos, int16_t *out, int n)
{
	return flash_drv_read(fl, (uint8_t *)out, n * 2, slot_addr(slot) +
			      SND_DATA + pos * 2) == WM_SUCCESS ? 0 : -1;
}

/* the name goes into JSON texts: valid UTF-8 without control characters,
 * quotation marks and backslashes */
static int name_ok(const char *s)
{
	int more = 0;

	if (!*s || *s == ' ')
		return 0;
	for (; *s; s++) {
		unsigned char c = *s;

		if (more) {
			if ((c & 0xc0) != 0x80)
				return 0;
			more--;
		} else if (c < 0x20 || c == 0x7f || c == '"' || c == '\\') {
			return 0;
		} else if (c >= 0x80) {
			if (c >= 0xc2 && c <= 0xdf)
				more = 1;
			else if ((c & 0xf0) == 0xe0)
				more = 2;
			else if (c >= 0xf0 && c <= 0xf4)
				more = 3;
			else
				return 0;
		}
	}
	return more == 0;
}

/* a tone that is playing reads from the flash */
void snd_quiet(void)
{
	int i;

	siren_stop();
	for (i = 0; siren_active() && i < 200; i++)
		os_thread_sleep(os_msec_to_ticks(10));
}

/* ---- upload ---- */
static struct snd_hdr up;
static int up_slot;
static uint32_t up_off, up_erased;

int snd_begin(uint32_t total, const char *name, char *msg, int msglen)
{
	int i;

	if (!slots) {
		snprintf(msg, msglen, "kein Speicher fuer eigene Toene");
		return -1;
	}
	if (total < 2 || total % 2 || total > SND_ROOM - SND_DATA) {
		snprintf(msg, msglen, "Groesse %lu passt nicht (max %lu)",
			 (unsigned long)total,
			 (unsigned long)(SND_ROOM - SND_DATA));
		return -1;
	}
	if (strlen(name) >= SND_NAME) {
		snprintf(msg, msglen, "Name zu lang");
		return -1;
	}
	if (!name_ok(name)) {
		snprintf(msg, msglen, "Name fehlt oder enthaelt ungueltige "
			 "Zeichen");
		return -1;
	}
	i = siren_find(name);
	if (i >= 0 && i < TONES) {
		snprintf(msg, msglen, "So heisst schon ein eingebauter Ton");
		return -1;
	}
	up_slot = snd_find(name);	/* same name: replace it */
	for (i = 0; up_slot < 0 && i < slots; i++)
		if (!own_tones[i].samples)
			up_slot = i;
	if (up_slot < 0) {
		snprintf(msg, msglen, "Alle %d Plaetze sind belegt", slots);
		return -1;
	}
	own_tones[up_slot].samples = 0;
	snd_quiet();
	memset(&up, 0, sizeof(up));
	up.magic = SND_MAGIC;
	up.bytes = total;
	up.not_bytes = ~total;
	strcpy(up.name, name);
	up_off = up_erased = 0;
	return 0;
}

int snd_data(const uint8_t *data, uint32_t len, char *msg, int msglen)
{
	uint32_t a = slot_addr(up_slot);

	if (up_off + len > up.bytes) {
		snprintf(msg, msglen, "zu viele Daten");
		return -1;
	}
	while (up_erased < SND_DATA + up_off + len) {
		if (flash_drv_erase(fl, a + up_erased, ERASE) != WM_SUCCESS) {
			snprintf(msg, msglen, "Loeschen fehlgeschlagen");
			return -1;
		}
		up_erased += ERASE;
	}
	if (flash_drv_write(fl, data, len, a + SND_DATA + up_off) !=
	    WM_SUCCESS) {
		snprintf(msg, msglen, "Schreiben bei %lu fehlgeschlagen",
			 (unsigned long)up_off);
		return -1;
	}
	up.crc = crc32_mrvl(data, len, up.crc);
	up_off += len;
	return 0;
}

int snd_end(char *msg, int msglen)
{
	static uint8_t buf[512];
	uint32_t a = slot_addr(up_slot), o, n, crc = 0;

	if (up_off != up.bytes) {
		snprintf(msg, msglen, "unvollstaendig (%lu von %lu)",
			 (unsigned long)up_off, (unsigned long)up.bytes);
		return -1;
	}
	for (o = 0; o < up.bytes; o += n) {
		n = up.bytes - o > sizeof(buf) ? sizeof(buf) : up.bytes - o;
		if (flash_drv_read(fl, buf, n, a + SND_DATA + o) != WM_SUCCESS)
			break;
		crc = crc32_mrvl(buf, n, crc);
	}
	if (o < up.bytes || crc != up.crc ||
	    flash_drv_write(fl, (uint8_t *)&up, sizeof(up), a) != WM_SUCCESS) {
		snprintf(msg, msglen, "Pruefung fehlgeschlagen");
		return -1;
	}
	memcpy(own_tones[up_slot].name, up.name, SND_NAME);
	own_tones[up_slot].samples = up.bytes / 2;
	snprintf(msg, msglen, "Ton gespeichert");
	return 0;
}

/* The place stays free. The header of a replaced tone may still be there if
 * nothing was erased yet, then the old tone comes back. */
void snd_abort(void)
{
	struct snd_hdr h;

	if (!up_erased && flash_drv_read(fl, (uint8_t *)&h, sizeof(h),
					 slot_addr(up_slot)) == WM_SUCCESS &&
	    h.magic == SND_MAGIC && !strcmp(h.name, own_tones[up_slot].name))
		own_tones[up_slot].samples = h.bytes / 2;
}

int snd_delete(int slot)
{
	if (slot < 0 || slot >= slots || !own_tones[slot].samples)
		return -1;
	own_tones[slot].samples = 0;
	snd_quiet();
	return flash_drv_erase(fl, slot_addr(slot), SND_DATA) == WM_SUCCESS ?
	       0 : -1;
}
