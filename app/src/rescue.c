/* What helps when a firmware does not run:
 * - a crash restarts the chip (the SDK would stop forever), so the counter of
 *   the unconfirmed starts in main.c gets on and the other bank comes back
 * - the button held while switching on starts the firmware of the other bank
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "dgw.h"

/* ---- crash ---- */

#define CRASH_MAGIC 0x48535243	/* "CRSH" */
#define ALIVE_MAGIC 0x56494c41	/* "ALIV", pc = the reason */
#define WHY_MAGIC   0x3f594857	/* "WHY?", pc = WHY_... */
#define RUN_MAGIC   0x214e5552	/* "RUN!" */

/* survives the restart, but not a power cut */
static struct crash {
	uint32_t magic, pc, lr, cfsr, addr;
} crash __attribute__((section(".nvram_uninit")));
static struct crash last;	/* as it was before this start */

#ifdef __arm__
void arch_reboot(void);

/* Replaces the weak one of the SDK. In RAM like the other fault handlers, the
 * flash may be the reason. */
__attribute__((section(".ram.crash"), used))
void HardFault_IRQHandler_C(uint32_t *msp, uint32_t *psp)
{
	/* bit 2 of LR: a thread was running, the registers are on its stack */
	uint32_t *sp = ((uint32_t)__builtin_return_address(0) & 4) ? psp : msp;
	uint32_t a = (uint32_t)sp;

	crash.cfsr = *(volatile uint32_t *)0xE000ED28;
	crash.addr = *(volatile uint32_t *)0xE000ED38;
	crash.pc = crash.lr = 0;
	if (!(a & 3) && ((a >= 0x100000 && a < 0x15ffe0) ||
			 (a >= 0x20000000 && a < 0x2001ffe0))) {
		crash.lr = sp[5];
		crash.pc = sp[6];
	}
	crash.magic = CRASH_MAGIC;
	arch_reboot();
}
#endif

/* magic: RUN = the firmware runs, still there after a reset from outside or by
 * the watchdog. Any other value: the power was off. */
void crash_init(void)
{
	last = crash;
	if (last.magic == CRASH_MAGIC)
		wmprintf("[dgw] Neustart nach Absturz, PC 0x%x LR 0x%x\r\n",
			 (unsigned)last.pc, (unsigned)last.lr);
	crash.magic = RUN_MAGIC;
}

void crash_note(int why)
{
	crash.pc = why;
	crash.magic = ALIVE_MAGIC;
}

/* the first one counts, reboot_later() also takes only that one */
void restart_note(int why)
{
	if (rebooting)
		return;
	crash.pc = why;
	crash.magic = WHY_MAGIC;
}

/* why the firmware has started, for Home Assistant and the web page */
const char *start_reason(void)
{
	static const char *const why[] = {
		"Neustart", "Neustart \303\274ber den Knopf",
		"Einstellungen ge\303\244ndert", "Firmware-Update",
		"andere Speicherbank gew\303\244hlt",
		"WLAN-Einrichtung \303\274ber die Taste",
		"R\303\274ckfall auf die vorherige Firmware",
		"neues WLAN eingerichtet", "Einrichtungs-WLAN beendet",
		"Werkseinstellungen" };
	static const char *const alive[] = {
		"Verbindung zu Home Assistant hing", "Weboberfl\303\244che hing",
		"Licht hing", "Taste hing", "lange kein WLAN" };

	switch (last.magic) {
	case CRASH_MAGIC:
		return "Absturz";
	case ALIVE_MAGIC:
		return last.pc <= ALIVE_N ? alive[last.pc] : "\303\234berwachung";
	case WHY_MAGIC:
		return last.pc < WHY_N ? why[last.pc] : why[0];
	case RUN_MAGIC:
		return "unerwartet, Watchdog oder Reset";
	default:
		return "Strom eingeschaltet";
	}
}

int crash_diag(char *out, int outlen)
{
	int n = snprintf(out, outlen, "Letzter Start: %s\n", start_reason());

	if (last.magic == CRASH_MAGIC && n < outlen)
		n += snprintf(out + n, outlen - n, "PC 0x%x, LR 0x%x, "
			      "Status 0x%x, Adresse 0x%x\n",
			      (unsigned)last.pc, (unsigned)last.lr,
			      (unsigned)last.cfsr, (unsigned)last.addr);
	return n < outlen ? n : outlen - 1;
}

#ifndef DGW_MINI
#ifndef __arm__
struct log_keep log_keep_pc;
#endif

/* outlen > LOG_SIZE, so everything fits */
int log_text(char *out, int outlen)
{
	uint32_t pos = LOG_KEEP->pos, i;
	int n = 0;

	if (LOG_KEEP->magic != LOG_MAGIC || pos > 2 * LOG_SIZE)
		return snprintf(out, outlen, "Keine Ausgaben gespeichert.\n");
	for (i = pos > LOG_SIZE ? pos - LOG_SIZE : 0; i < pos && n < outlen - 1; i++) {
		uint32_t at = i % LOG_SIZE;
		char c = LOG_KEEP->text[at / 4] >> (8 * (at & 3));

		out[n++] = c == '\n' || (unsigned char)c >= ' ' ? c : '?';
	}
	out[n] = 0;
	return n;
}
#endif

/* ---- button while switching on ---- */

#define HOLD_MS    3000
#define RELEASE_MS 30000
#define STEP_MS    20
#define LEARN_MS   60000

/* Level of the button when nobody touches it. Not known from the board, so
 * the firmware learns it: the level that stays the same for a minute. */
static int idle_level(void)
{
	char b[4] = "";

	psm_get_single("dgw", "btn_idle", b, sizeof(b));
	return b[0] == '0' ? 0 : b[0] == '1' ? 1 : -1;
}

/* called all the time by the sensor thread */
void button_learn(int level, uint32_t now)
{
	static int last_level = -1, stored = -2;
	static uint32_t since;

	if (level != last_level) {
		last_level = level;
		since = now;
		return;
	}
	if (stored == -2)
		stored = idle_level();
	if (stored == level || now - since < LEARN_MS)
		return;
	if (psm_set_single("dgw", "btn_idle", level ? "1" : "0") == 0)
		wmprintf("[dgw] Taste gelernt, Ruhepegel %d\r\n", level);
	stored = level;
}

int button_idle(void)
{
	int i = idle_level();

	return i < 0 ? button_level() : i;
}

/* 1 = the other bank is active now, the chip has to restart.
 * The bank changes only after the button is released, otherwise the other
 * firmware would see it pressed as well and change back. */
int button_other_bank(void)
{
	static char msg[120];
	int idle = idle_level(), t;

	if (idle < 0 || button_level() == idle)
		return 0;
	led_status(4);
	for (t = 0; t < HOLD_MS; t += STEP_MS) {
		os_thread_sleep(os_msec_to_ticks(STEP_MS));
		if (button_level() == idle)
			return 0;
	}
	led_status(5);
	for (t = 0; button_level() != idle; t += STEP_MS) {
		if (t >= RELEASE_MS) {
			wmprintf("[dgw] Taste klemmt, normaler Start\r\n");
			return 0;
		}
		os_thread_sleep(os_msec_to_ticks(STEP_MS));
	}
	if (fw_switch_to_other(msg, sizeof(msg)) < 0) {
		wmprintf("[dgw] Taste: %s\r\n", msg);
		return 0;
	}
	wmprintf("[dgw] Taste beim Einschalten: %s\r\n", msg);
	if (!cfg.confirmed) {
		/* the person wants the other one, so no way back by itself */
		psm_set_single("dgw", "rollback", "1");
		psm_set_single("dgw", "bootcnt", "0");
	}
	return 1;
}
