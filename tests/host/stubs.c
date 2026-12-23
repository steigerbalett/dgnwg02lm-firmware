#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dgw.h"
#include "table.h"
static unsigned long now_ms;
unsigned long host_ms(void) { return now_ms; }
void os_thread_sleep(unsigned long t) { now_ms += t ? t : 1; }
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p) { printf("  [stub] thread %s\n", n); return 0; }
void pm_reboot_soc(void) {}
void alive_feed(void) {}
/* Flash mit 16 MB. fl_cut: nach so vielen Schreib- und Loeschbefehlen ist der Strom weg. */
uint8_t FL[0x1000000];
static mdev_t fdev;
int fl_writes, fl_fail_at = -1, fl_cut = -1, fl_ops;
static int off(void) { return fl_cut >= 0 && fl_ops++ >= fl_cut; }
mdev_t *flash_drv_open(int dev) { return &fdev; }
int flash_drv_close(mdev_t *d) { return 0; }
int flash_drv_erase(mdev_t *d, unsigned long st, unsigned long sz) { if (st % 4096 || sz % 4096 || st + sz > sizeof FL) abort(); if (!off()) memset(FL + st, 0xff, sz); return 0; }
int flash_drv_write(mdev_t *d, const uint8_t *b, uint32_t n, uint32_t a) {
	uint32_t i;
	if (fl_writes++ == fl_fail_at) return -1;
	if (!off()) for (i = 0; i < n; i++) FL[a + i] &= b[i];   /* NOR: only 1->0 */
	return 0; }
int flash_drv_read(mdev_t *d, uint8_t *b, uint32_t n, uint32_t a) { if (a + n > sizeof FL) abort(); memcpy(b, FL + a, n); return 0; }
/* Partitionen wie im SDK: part_init liest die Tabelle nur einmal nach dem Start, danach gilt die Kopie im RAM. */
static struct table T; static int once;
_Static_assert(sizeof(struct entry) == sizeof(struct partition_entry), "");
void part_restart(void);
void part_first(void) {      /* die Tabelle, mit der das Geraet verkauft wurde, Bank A laeuft */
	static const struct entry e[] = { { 0, 0, "boot2", 0, 0, 0x6000, 1 }, { 4, 0, "psm", 0, 0x6000, 0x4000, 1 }, { 1, 0, "appfw", 0, 0xa000, 0x96000, 13 }, { 6, 0, "userdata", 0, 0xa0000, 0xa000, 1 },
		{ 5, 0, "mcufw", 0, 0xaa000, 0x60000, 1 }, { 2, 0, "wififw", 0, 0x10a000, 0x30000, 1 }, { 2, 0, "wififw", 0, 0x13a000, 0x30000, 1 }, { 1, 0, "appfw", 0, 0x16a000, 0x96000, 12 }, { 7, 0, "musicfw", 0, 0x200000, 0xe00000, 1 } };
	struct table t = { 0x54504d57, 1, 9, 11 }; memcpy(t.e, e, sizeof e); uint32_t n = table_seal(&t); memset(FL + 0x4000, 0xff, 0x2000); memcpy(FL + 0x4000, &t, n); part_restart(); }
int part_init(void) {
	struct table a, b; if (once) return 0; memcpy(&a, FL + 0x4000, sizeof a); memcpy(&b, FL + 0x5000, sizeof b);
	int x = table_ok(&a), y = table_ok(&b); if (!x && !y) return -1;
	T = y && (!x || b.gen > a.gen) ? b : a; once = 1; return 0; }
void part_restart(void) { once = 0; part_init(); }
/* So waehlt der Bootloader: Der Kopf entscheidet, sind die Eintraege dann falsch, startet nichts. 0 = nichts */
uint32_t boot2(void) {
	struct table t[2], *p = NULL; for (int i = 0; i < 2; i++) { memcpy(&t[i], FL + 0x4000 + 0x1000 * i, sizeof t[i]); if (t[i].magic == 0x54504d57 && crc32_mrvl(&t[i], 12, 0) == t[i].crc && (!p || t[i].gen > p->gen)) p = &t[i]; }
	if (!p || !table_ok(p)) return 0;
	struct entry *b = NULL; for (int i = 0; i < p->n; i++) if (!strncmp(p->e[i].name, "appfw", 8) && (!b || p->e[i].gen > b->gen)) b = &p->e[i];
	return b ? b->start : 0; }
static struct partition_entry *bank(int newest) {
	struct entry *a = NULL, *b = NULL; for (int i = 0; i < T.n; i++) if (!strncmp(T.e[i].name, "appfw", 8)) { if (!a) a = &T.e[i]; else b = &T.e[i]; }
	return (struct partition_entry *)((a->gen > b->gen) == newest ? a : b); }
struct partition_entry *part_get_active_partition_by_name(const char *n, short *i) { return bank(1); }
struct partition_entry *part_get_passive_partition_by_name(const char *n, short *i) { return bank(0); }
struct partition_entry *part_get_layout_by_name(const char *n, short *k) {
	for (int i = *k; i < T.n; i++) if (!strncmp(T.e[i].name, n, 8)) { *k = i + 1; return (struct partition_entry *)&T.e[i]; } return NULL; }
void part_to_flash_desc(struct partition_entry *p, flash_desc_t *f) { f->fl_dev = 0; f->fl_start = p->start; f->fl_size = p->size; }
int playing, told; void siren_stop(void) { playing = 0; } int siren_active(void) { return playing; } int siren_find(const char *s) { return snd_find(s) < 0 ? -1 : TONES + snd_find(s); } void ha_tones_changed(void) { told++; }
struct dgw_cfg cfg;
void cfg_set_confirmed(int v) { cfg.confirmed = v; }
int psm_set_single(const char *m, const char *k, const char *v) { return 0; }
