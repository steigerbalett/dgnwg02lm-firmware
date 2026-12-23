/* Reads the flash from inside the chip, for swd_basis.py. OpenOCD fetches every
 * single byte with several requests over USB, that takes minutes. This runs in the
 * RAM of the halted chip: reads a range, makes the checksum and leaves the data in
 * the RAM, from where OpenOCD gets it in one piece. Only the read command (0x03) is
 * used, with the same registers and in the same order as OpenOCD and the SDK.
 *
 * Build: tools/schnell/bauen.sh
 */
#include <stdint.h>

#define R(o) (*(volatile uint32_t *)(0x46010000 + (o)))
#define CNTL R(0x00)
#define CONF R(0x04)
#define DIN  R(0x0c)
#define LIMIT 2000000	/* tries, then it gives up */

struct job {
	uint32_t from, len, keep;	/* keep = 1: data into the buffer */
	uint32_t state;		/* 1 = done, else where it stopped */
	uint32_t crc;
};
#define JOB ((volatile struct job *)0x20010400)
#define BUF ((volatile uint8_t *)0x20010800)

static int wait(volatile uint32_t *r, uint32_t mask, uint32_t want)
{
	uint32_t n;

	for (n = 0; n < LIMIT; n++)
		if ((*r & mask) == want)
			return 0;
	return -1;
}

static uint32_t run(void)
{
	uint32_t i, k, c = 0, len = JOB->len;

	CONF |= 1 << 9;				/* empty the buffers */
	if (wait(&CONF, 1 << 9, 0))
		return 2;
	R(0x1c) = 0x31;				/* 1 byte command, 3 address */
	R(0x20) = len;
	R(0x14) = JOB->from;
	R(0x10) = 0x03;				/* read */
	CONF &= ~(7 << 10);			/* one data line */
	CNTL |= 1;				/* select the flash */
	if (wait(&CNTL, 2, 2))
		return 3;
	CONF = (CONF & ~(1 << 13)) | 1 << 15;	/* start reading */
	for (i = 0; i < len; i++) {
		uint8_t b;

		if (wait(&CNTL, 1 << 4, 0))
			return 4;
		b = DIN;
		if (JOB->keep)
			BUF[i] = b;
		c ^= b;
		for (k = 0; k < 8; k++)
			c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
	}
	CNTL &= ~1;
	if (wait(&CNTL, 2, 2))
		return 5;
	JOB->crc = c;
	return 1;
}

__attribute__((used)) static void go(void)
{
	JOB->state = run();
	while (1)
		__asm__("bkpt #0");
}

__attribute__((naked, section(".start"))) void start(void)
{
	__asm__("cpsid i\n ldr r0, =0x2001c000\n mov sp, r0\n b go\n .ltorg");
}
