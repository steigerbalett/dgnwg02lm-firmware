/* The way back when this firmware does not even start.
 *
 * main.c goes back to the other bank after an update that does not work, but it
 * needs FreeRTOS, the settings and the libraries of the SDK for that. A
 * firmware that dies before stays dead, and only SWD helps. So this here comes
 * first and uses nothing but the chip and the flash functions of the SDK that
 * need no system: it counts the starts that do not get through, starts the
 * watchdog in case something hangs, and after a few of them makes the other bank
 * active by itself. */
#include <string.h>
#include <wmstdio.h>
#include <mw300.h>
#include <mw300_driver.h>
#include <mw300_flash.h>
#include <mw300_wdt.h>
#include <mw300_clock.h>
#include "dgw.h"
#include "table.h"
#include "netz.h"

#define SECTOR 0x1000

/* retention RAM, behind the variables of the SDK and in front of the log. Only a
 * power cut clears it. */
#define KEEP_MAGIC 0x59524145	/* "EARY" */
static volatile struct keep {
	uint32_t magic;
	uint32_t starts;	/* in a row that did not get through */
	uint32_t changes;	/* of the bank since the power came */
} *const keep = (void *)0x480c0700;

/* After so many starts it goes back, normally from os_init() with the clocks
 * running. If not even that is reached, from the first step on. */
#define STARTS_MAX 3
#define STARTS_FIRST 6
/* Two firmwares that both do not start would otherwise change the bank for ever
 * and wear out the flash. */
#define CHANGES_MAX 20

/* ---- flash, without the program in it ---- */

enum { READ, ERASE, WRITE };

/* The program normally runs out of the flash. The chip can either do that or
 * talk to the flash itself, so this function has to be in RAM and must not be
 * interrupted. */
__attribute__((section(".ram.early"), noinline))
static int raw(int what, uint32_t addr, void *data, uint32_t len)
{
	uint32_t irq = __get_PRIMASK(), mode = FLASHC->FCCR.WORDVAL, n;
	int ok;

	__disable_irq();
	FLASHC->FCCR.BF.CACHE_EN = 0;
	if (FLASHC->FCCR.BF.CMD_TYPE == FLASHC_HW_CMD_FRQIOC) {
		/* the flash waits for the next address without a command */
		FLASHC->FCCR.BF.CMD_TYPE = FLASHC_HW_CMD_ECRQ;
		for (n = 0; n < 1000000 && !FLASHC->FCSR.BF.CONT_RD_MD_EXIT_DONE; n++)
			;
		FLASHC->FCSR.BF.CONT_RD_MD_EXIT_DONE = 1;
	}
	FLASHC->FCCR.BF.FLASHC_PAD_EN = 0;

	if (what == READ)
		ok = FLASH_Read(FLASH_FAST_READ, addr, data, len) == len;
	else if (what == ERASE)
		ok = FLASH_SectorErase(addr / SECTOR) == DSUCCESS;
	else
		ok = FLASH_Write(FLASH_PROGRAM_NORMAL, addr, data, len) == DSUCCESS;

	FLASHC->FCCR.BF.CACHE_LINE_FLUSH = 1;
	for (n = 0; n < 1000000 && FLASHC->FCCR.BF.CACHE_LINE_FLUSH; n++)
		;
	FLASHC->FCCR.WORDVAL = mode;
	__set_PRIMASK(irq);
	return ok;
}

/* ---- table of the partitions ---- */

static struct table t[2];

/* a whole firmware is there, all check sums are right */
static int bank_ok(const struct entry *b)
{
	static uint32_t head[50], buf[256];	/* 200 bytes, like the boot loader */
	uint32_t i, at, n, crc;

	if (!raw(READ, b->start, head, sizeof(head)) || head[0] != 0x4c56524d /* "MRVL" */
	    || head[1] != 0x2e9cf17b || !head[3] || head[3] > 9)
		return 0;
	for (i = 0; i < head[3]; i++) {
		const uint32_t *s = &head[5 + 5 * i];	/* type, offset, length, address, crc */

		if (s[1] > b->size || s[2] > b->size - s[1])
			return 0;
		for (at = 0, crc = 0; at < s[2]; at += n) {
			n = s[2] - at < sizeof(buf) ? s[2] - at : sizeof(buf);
			if (!raw(READ, b->start + s[1] + at, buf, n))
				return 0;
			crc = crc32_mrvl(buf, n, crc);
			if (!(at & 0xffff))
				WDT_RestartCounter();
		}
		if (crc != s[4])
			return 0;
	}
	return 1;
}

/* the text says what happened, returns only if there is no other bank */
static void other_bank(void)
{
	struct entry *now = NULL, *other = NULL, *e;
	struct table *p;
	uint32_t len;
	int i, ok[2];

	if (CLK_GetSystemClk() > 50000000)
		CLK_ModuleClkDivider(CLK_QSPI0, 4);	/* it cannot do more than 50 MHz */
	for (i = 0; i < 2; i++)
		ok[i] = raw(READ, i ? TABLE_B : TABLE_A, &t[i], sizeof(t[i])) && table_ok(&t[i]);
	if (!ok[0] && !ok[1]) {
		log_add("[dgw] keine gueltige Partitionstabelle\n");
		return;
	}
	i = ok[1] && (!ok[0] || t[1].gen > t[0].gen);
	p = &t[i];
	for (e = p->e; e < p->e + p->n; e++) {
		if (strncmp(e->name, "appfw", sizeof(e->name)))
			continue;
		if (!now || e->gen > now->gen) {
			other = now;
			now = e;
		} else
			other = e;
	}
	if (!other || !bank_ok(other)) {
		log_add("[dgw] in der anderen Bank ist keine Firmware\n");
		return;
	}
	/* The new table goes to the other place. Until it is complete, the
	 * boot loader takes the old one. */
	other->gen = now->gen + 1;
	len = table_seal(p);
	keep->changes++;
	if (!raw(ERASE, i ? TABLE_A : TABLE_B, NULL, 0)
	    || !raw(WRITE, (i ? TABLE_A : TABLE_B) + TABLE_HEAD, p->e, len - TABLE_HEAD)
	    || !raw(WRITE, i ? TABLE_A : TABLE_B, p, TABLE_HEAD)) {
		log_add("[dgw] Umschalten der Bank fehlgeschlagen\n");
		return;
	}
	log_add("[dgw] andere Bank aktiv, Neustart\n");
	keep->starts = 0;
	restart_note(WHY_FALLBACK);
	NVIC_SystemReset();
}

static void check(uint32_t max)
{
	if (keep->starts <= max || keep->changes >= CHANGES_MAX)
		return;
	log_add("[dgw] kommt nicht durch den Start: Rueckfall\n");
	other_bank();
	keep->starts = 0;	/* no way back, so at least not every time */
}

/* ---- called while starting, in this order ---- */

/* the first thing the start code of the SDK calls, the clocks are still those
 * of the boot loader */
void early_start(void)
{
	WDT_Config_Type wdt = {
		.timeoutVal = 15,	/* the longest, about 40 s: somebody may hold the button */
		.mode = WDT_MODE_RESET,
		.resetPulseLen = WDT_RESET_PULSE_LEN_2,
	};

	SCB->CPACR |= 0xf << 20;	/* FPU on, before anything can use it */
	log_ready();
	if (keep->magic != KEEP_MAGIC) {
		keep->starts = keep->changes = 0;
		keep->magic = KEEP_MAGIC;
	}
	keep->starts++;
	log_add("[dgw] Start " DGW_VERSION "\n");
	CLK_ModuleClkEnable(CLK_WDT);
	WDT_Init(&wdt);
	WDT_Enable();
	WDT_Init(&wdt);		/* again, in case it did not take that without its clock */
	WDT_RestartCounter();
	check(STARTS_FIRST);
}

/* the clocks run, FreeRTOS does not yet */
void early_clocks(void)
{
	log_add("[dgw] Takt laeuft\n");
	check(STARTS_MAX);
}

/* main() got through, from here on main.c and alive.c look after it */
void early_done(void)
{
	keep->starts = 0;
	keep->changes = 0;
}
