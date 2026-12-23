/* Table of the partitions, as the boot loader knows it. There are two copies, the one with
 * the higher number counts. A change goes to the other copy, and there the first TABLE_HEAD
 * bytes are written last: the boot loader takes a copy as soon as those are right, and does
 * not start at all if the entries behind them are not. */
#ifndef DGW_TABLE_H
#define DGW_TABLE_H
#include <stdint.h>

#define TABLE_A 0x4000
#define TABLE_B 0x5000
#define TABLE_ROOM 0x1000	/* for one copy */
#define TABLE_HEAD 16
#define ENTRIES_MAX 64

struct entry {
	uint8_t type, device;
	char name[8];
	uint16_t none;
	uint32_t start, size, gen;
};

struct table {
	uint32_t magic;
	uint16_t version, n;
	uint32_t gen, crc;
	struct entry e[ENTRIES_MAX];
	uint32_t room;		/* for the checksum if all entries are used */
};
_Static_assert(sizeof(struct entry) == 24, "the boot loader knows it like this");
_Static_assert(__builtin_offsetof(struct table, e) == TABLE_HEAD, "and this");

uint32_t crc32_mrvl(const void *data, uint32_t len, uint32_t crc);

static inline uint32_t *table_body_crc(struct table *t)
{
	return (uint32_t *)&t->e[t->n];
}

static inline int table_ok(struct table *t)
{
	return t->magic == 0x54504d57 /* "WMPT" */ && t->version == 1 &&
	       t->n && t->n <= ENTRIES_MAX && crc32_mrvl(t, 12, 0) == t->crc &&
	       crc32_mrvl(t->e, t->n * sizeof(t->e[0]), 0) == *table_body_crc(t);
}

/* the next number and new checksums, returns the length */
static inline uint32_t table_seal(struct table *t)
{
	t->gen++;
	t->crc = crc32_mrvl(t, 12, 0);
	*table_body_crc(t) = crc32_mrvl(t->e, t->n * sizeof(t->e[0]), 0);
	return (char *)(table_body_crc(t) + 1) - (char *)t;
}

#endif
