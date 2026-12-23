/* Firmware update into the passive "appfw" bank (A/B), and bank switch.
 * Image format (Marvell WMSDK):
 *   header: "MRVL", 0x2e9cf17b, time, seg_cnt, entry
 *   seg_cnt x { type, offset, len, laddr, crc32 }  (crc: reflected, init 0)
 */
#include <string.h>
#include <stdio.h>
#include "dgw.h"

#define IMG_MAGIC 0x4c56524d	/* "MRVL" little endian */
#define IMG_SIG   0x2e9cf17b
#define HDR_LEN   0xc8

struct img_hdr {
	uint32_t magic, sig, time, seg_cnt, entry;
};
struct seg_hdr {
	uint32_t type, offset, len, laddr, crc;
};

static mdev_t *fl;
static flash_desc_t fd;
static struct partition_entry *target;
static uint32_t ota_total, ota_off;
static uint8_t hdr_buf[HDR_LEN];
static int busy;		/* stays set once another bank is active */
static const uint8_t *key;	/* the firmware needs a signature for this one */

/* Text that tells for which device a firmware is. The other checks also let
 * firmware for other devices with the same chip pass, and that would have no
 * way back. */
static const char mark[] = "DGNWG02LM Firmware";
static int mark_at, ours;

static void find_mark(const uint8_t *d, uint32_t len)
{
	for (; len && !ours; len--, d++) {
		/* the first character is not in the text again */
		if (*d != mark[mark_at])
			mark_at = 0;
		if (*d == mark[mark_at] && !mark[++mark_at])
			ours = 1;
	}
}

static int check_header(const uint8_t *h, uint32_t total, char *msg, int msglen)
{
	struct img_hdr ih;
	struct seg_hdr sh;
	uint32_t i;
	int has_xip = 0;

	memcpy(&ih, h, sizeof(ih));
	if (ih.magic != IMG_MAGIC || ih.sig != IMG_SIG) {
		snprintf(msg, msglen, "keine Marvell-Firmware (Kennung fehlt)");
		return -1;
	}
	if (ih.seg_cnt == 0 || ih.seg_cnt > 9) {
		snprintf(msg, msglen, "ungueltige Segmentzahl %lu",
			 (unsigned long)ih.seg_cnt);
		return -1;
	}
	for (i = 0; i < ih.seg_cnt; i++) {
		memcpy(&sh, h + sizeof(ih) + i * sizeof(sh), sizeof(sh));
		if (sh.offset < HDR_LEN || sh.offset > total ||
		    sh.len > total - sh.offset) {
			snprintf(msg, msglen, "Segment %lu ausserhalb der Datei",
				 (unsigned long)i);
			return -1;
		}
		if (sh.laddr >= 0x1f000000 && sh.laddr < 0x20000000) {
			/* XIP code must sit at its own offset in the bank */
			if (sh.laddr - 0x1f000000 != sh.offset) {
				snprintf(msg, msglen, "XIP-Segment falsch gelinkt");
				return -1;
			}
			if (ih.entry >= sh.laddr && ih.entry < sh.laddr + sh.len)
				has_xip = 1;
		}
	}
	if (!has_xip) {
		snprintf(msg, msglen, "Einsprungadresse nicht im XIP-Code");
		return -1;
	}
	return 0;
}

/* The flash and the decryption keep the chip busy. After every 4 KB the others have
 * a turn, first of all the web page, which waits for the progress. */
static void rest(uint32_t at, uint32_t len)
{
	if ((at ^ (at + len)) >> 12) {
		alive_feed();
		os_thread_sleep(os_msec_to_ticks(2));
	}
}

/* Nothing else runs while the flash erases, so this goes block by block. */
static int erase_bank(void)
{
	uint32_t a = fd.fl_start, end = fd.fl_start + fd.fl_size, n;

	for (; a < end; a += n) {
		n = 0x10000 - (a & 0xffff);
		if (n > end - a)
			n = end - a;
		if (flash_drv_erase(fl, a, n) != WM_SUCCESS)
			return -1;
		alive_feed();
		os_thread_sleep(os_msec_to_ticks(10));
	}
	return 0;
}

/* a bigger firmware needs bigger banks, see layout.c */
static int grow(char *msg, int msglen)
{
	int rc;
	short idx = 0;

#ifndef DGW_MINI
	snd_quiet();
#endif
	rc = layout_grow(msg, msglen);
	target = part_get_passive_partition_by_name("appfw", &idx);
#ifndef DGW_MINI
	if (!rc) {
		snd_init();	/* there is one place less */
		ha_tones_changed();
	}
#endif
	return target ? rc : -1;
}

int ota_begin(uint32_t total, char *msg, int msglen)
{
	short idx = 0;

	if (busy) {
		snprintf(msg, msglen, "Update oder Neustart laeuft bereits");
		return -1;
	}
	target = part_get_passive_partition_by_name("appfw", &idx);
	if (!target) {
		snprintf(msg, msglen, "keine passive appfw-Partition");
		return -1;
	}
	if (total < HDR_LEN || total > BANK_MAX) {
		snprintf(msg, msglen, "Groesse %lu passt nicht (max %lu)",
			 (unsigned long)total, (unsigned long)BANK_MAX);
		return -1;
	}
	if (total > target->size && grow(msg, msglen) < 0)
		return -1;
	if (total > target->size) {
		snprintf(msg, msglen, "Die B\303\244nke sind noch zu klein. Bitte "
			 "neu starten und noch einmal versuchen");
		return -1;
	}
	part_to_flash_desc(target, &fd);
	fl = flash_drv_open(fd.fl_dev);
	if (!fl) {
		snprintf(msg, msglen, "Flash nicht verfuegbar");
		return -1;
	}
	busy = 1;
	key = NULL;
	ota_total = total;
	ota_off = 0;
	return 0;
}

/* after ota_begin(): only with a signature. Until that is checked the bank has no
 * header, so whatever breaks off, nothing ever starts from there. */
void ota_need(const uint8_t *public_key)
{
	key = public_key;
}

int ota_data(const uint8_t *data, uint32_t len, char *msg, int msglen)
{
	if (!busy)
		return -1;
	if (ota_off + len > ota_total) {
		snprintf(msg, msglen, "zu viele Daten");
		return -1;
	}
	if (ota_off < HDR_LEN) {
		uint32_t n = HDR_LEN - ota_off;
		if (n > len)
			n = len;
		memcpy(hdr_buf + ota_off, data, n);
		if (ota_off + n < HDR_LEN) {
			ota_off += n;
			return 0;
		}
		/* the other bank is erased only for a firmware that fits */
		if (check_header(hdr_buf, ota_total, msg, msglen) < 0)
			return -1;
		wmprintf("[ota] schreibe %lu Bytes nach 0x%lx\r\n",
			 (unsigned long)ota_total, (unsigned long)fd.fl_start);
		if (erase_bank() < 0) {
			snprintf(msg, msglen, "Loeschen fehlgeschlagen");
			return -1;
		}
		if (!key && flash_drv_write(fl, hdr_buf, HDR_LEN, fd.fl_start)
		    != WM_SUCCESS) {
			snprintf(msg, msglen, "Schreiben bei 0 fehlgeschlagen");
			return -1;
		}
		ota_off = HDR_LEN;
		data += n;
		len -= n;
		if (!len)
			return 0;
	}
	if (flash_drv_write(fl, data, len, fd.fl_start + ota_off) != WM_SUCCESS) {
		snprintf(msg, msglen, "Schreiben bei %lu fehlgeschlagen",
			 (unsigned long)ota_off);
		return -1;
	}
	rest(ota_off, len);
	ota_off += len;
	return 0;
}

/* Reads the bank back and checks every segment. ota_total = room for it. */
static int verify_flash(char *msg, int msglen)
{
	static uint8_t buf[512];
	struct img_hdr ih;
	struct seg_hdr sh;
	uint32_t i, a, crc;

	ours = mark_at = 0;
	if (flash_drv_read(fl, hdr_buf, HDR_LEN, fd.fl_start) != WM_SUCCESS)
		return -1;
	if (check_header(hdr_buf, ota_total, msg, msglen) < 0)
		return -1;
	memcpy(&ih, hdr_buf, sizeof(ih));
	for (i = 0; i < ih.seg_cnt; i++) {
		memcpy(&sh, hdr_buf + sizeof(ih) + i * sizeof(sh), sizeof(sh));
		crc = 0;
		for (a = 0; a < sh.len; a += sizeof(buf)) {
			uint32_t n = sh.len - a;
			if (n > sizeof(buf))
				n = sizeof(buf);
			if (flash_drv_read(fl, buf, n,
					   fd.fl_start + sh.offset + a) != WM_SUCCESS)
				return -1;
			crc = crc32_mrvl(buf, n, crc);
			find_mark(buf, n);
			rest(a, n);
		}
		if (crc != sh.crc) {
			snprintf(msg, msglen, "CRC von Segment %lu falsch",
				 (unsigned long)i);
			return -1;
		}
	}
	if (!ours) {
		snprintf(msg, msglen, "Firmware ist nicht fuer das DGNWG02LM");
		return -1;
	}
	return 0;
}

#ifndef DGW_MINI
/* what has arrived, for sign.c */
static int read_new(uint8_t *b, uint32_t n, uint32_t at)
{
	if (flash_drv_read(fl, b, n, fd.fl_start + at) != WM_SUCCESS)
		return -1;
	if (at < HDR_LEN)
		memcpy(b, hdr_buf + at, n < HDR_LEN - at ? n : HDR_LEN - at);
	return 0;
}

static int check_signature(char *msg, int msglen)
{
	int rc = sign_check(ota_total, read_new, key);

	if (rc != SIGN_OK)
		snprintf(msg, msglen, "%s", rc == SIGN_NONE ?
			 "Die Firmware ist nicht unterschrieben" :
			 "Die Unterschrift der Firmware ist falsch");
	else if (flash_drv_write(fl, hdr_buf, HDR_LEN, fd.fl_start) == WM_SUCCESS)
		return 0;
	return -1;
}
#endif

int ota_end(char *msg, int msglen)
{
	if (!busy)
		return -1;
	if (ota_off != ota_total) {
		snprintf(msg, msglen, "unvollstaendig (%lu von %lu)",
			 (unsigned long)ota_off, (unsigned long)ota_total);
		ota_abort();
		return -1;
	}
	msg[0] = 0;
	if (
#ifndef DGW_MINI
	    (key && check_signature(msg, msglen) < 0) ||
#endif
	    verify_flash(msg, msglen) < 0) {
		if (!msg[0])
			snprintf(msg, msglen, "Pruefung fehlgeschlagen");
		ota_abort();
		return -1;
	}
	if (layout_start(target->start) < 0) {
		snprintf(msg, msglen, "Umschalten der Bank fehlgeschlagen");
		ota_abort();
		return -1;
	}
	cfg_set_confirmed(0);
	psm_set_single("dgw", "bootcnt", "0");
	psm_set_single("dgw", "rollback", "0");
	flash_drv_close(fl);
	fl = NULL;	/* still busy: the passive bank is the running one now */
	snprintf(msg, msglen, "Update geschrieben und geprueft, Neustart ...");
	return 0;
}

void ota_abort(void)
{
	if (fl)
		flash_drv_close(fl);
	fl = NULL;
	busy = 0;
}

/* Make the other bank active. An update that broke off leaves a bank there that begins like a firmware, and once that is
 * active only SWD helps. So the whole bank is checked first. */
int fw_switch_to_other(char *msg, int msglen)
{
	short idx = 0;
	struct partition_entry *p = part_get_passive_partition_by_name("appfw",
								       &idx);
	int rc = -1;

	if (busy) {
		snprintf(msg, msglen, "Update oder Neustart laeuft bereits");
		return -1;
	}
	if (!p) {
		snprintf(msg, msglen, "keine zweite Bank");
		return -1;
	}
	busy = 1;
	msg[0] = 0;
	part_to_flash_desc(p, &fd);
	fl = flash_drv_open(fd.fl_dev);
	ota_total = p->size;
	if (fl)
		rc = verify_flash(msg, msglen);
	if (rc < 0) {
		static char why[60];

		snprintf(why, sizeof(why), "%s", msg[0] ? msg : "nicht lesbar");
		snprintf(msg, msglen, "In der anderen Bank ist keine "
			 "vollst\303\244ndige Firmware (%s)", why);
	} else if (layout_start(p->start) < 0) {
		snprintf(msg, msglen, "Umschalten fehlgeschlagen");
		rc = -1;
	}
	if (rc < 0) {
		ota_abort();
		return -1;
	}
	flash_drv_close(fl);
	fl = NULL;
	snprintf(msg, msglen, "andere Bank (0x%lx) aktiv, Neustart ...",
		 (unsigned long)p->start);
	return 0;
}

void fw_bank_info(char *out, int outlen)
{
	short i1 = 0, i2 = 0;
	struct partition_entry *a = part_get_active_partition_by_name("appfw", &i1);
	struct partition_entry *p = part_get_passive_partition_by_name("appfw", &i2);

	snprintf(out, outlen, "aktiv 0x%lx (Gen %lu), Reserve 0x%lx (Gen %lu), "
		 "je %lu KB",
		 a ? (unsigned long)a->start : 0, a ? (unsigned long)a->gen_level : 0,
		 p ? (unsigned long)p->start : 0, p ? (unsigned long)p->gen_level : 0,
		 p ? (unsigned long)p->size / 1024 : 0);
}
