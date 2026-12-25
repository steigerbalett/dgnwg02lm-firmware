/* Speaker: SSP1 as I2S master (GPIO35 CLK, GPIO36 FRM, GPIO38 TXD),
 * clocked from the audio PLL, fed by DMA. Frames: 2 slots of 32 bit
 * (left/right), 16-bit samples MSB-aligned, 44.1 kHz. The port stays enabled
 * between the sounds. The FIFO holds only 0.5 ms, a thread cannot keep it full.
 */
#include <string.h>
#include <stdio.h>
#include <mdev_pinmux.h>
#include <mdev_dma.h>
#include "dgw.h"
#include "recorded.h"

#define SSP1_REG(off) (*(volatile uint32_t *)(0x460D0000 + (off)))
#define SSCR0 SSP1_REG(0x00)
#define SSCR1 SSP1_REG(0x04)
#define SSSR  SSP1_REG(0x08)
#define SSDR  SSP1_REG(0x10)
#define SSPSP SSP1_REG(0x2c)
#define SSTSA SSP1_REG(0x30)
#define SSRSA SSP1_REG(0x34)
#define SSCR0_BITS	0x0010000f	/* bits of a slot, minus 1 */
#define SSCR0_32BIT	0x0010000f
#define SSCR0_FORMAT	0x00000030
#define SSCR0_PSP	0x00000030	/* free choice of the frame signal */
#define SSCR0_SSE	0x00000080	/* port on */
#define SSCR0_NO_RX_IRQ	0x00400000
#define SSCR0_NO_TX_IRQ	0x00800000
#define SSCR0_SLOTS	0x07000000	/* slots of a frame, minus 1 */
#define SSCR0_2SLOTS	0x01000000
#define SSCR0_BIT29	0x20000000	/* FIFO packing, off */
#define SSCR0_NET	0x80000000	/* several slots in a frame */
#define SSCR1_IRQS	0x00080003	/* RX, TX, timeout */
#define SSCR1_TX_LEVEL	0x000003c0	/* FIFO threshold, minus 1 */
#define SSCR1_TX_LEVEL_8 0x000001c0
#define SSCR1_RX_LEVEL	0x00003c00
#define SSCR1_RX_LEVEL_8 0x00001c00
#define SSCR1_TSRE	0x00200000	/* TX requests to the DMA controller */
#define SSCR1_RWOT	0x00800000	/* receive only */
#define SSCR1_SLAVE	0x03000000	/* bit clock and frame from outside */
#define SSCR1_BIT29	0x20000000
#define SSPSP_CLOCK_MODE 0x00000003
#define SSPSP_ACTIVE_HIGH 0x00000004	/* frame line, 0 = active low */
#define SSPSP_DELAYS	0x7d80fff0
#define SSPSP_WIDTH	0x003f0000	/* frame signal, in bit clocks */
#define SSPSP_WIDTH_32	0x00200000
#define SSPSP_BACK_TO_BACK 0x02000000
#define PMU_REG(off) (*(volatile uint32_t *)(0x480A0000 + (off)))
#define PINMUX_REG(pin) (*(volatile uint32_t *)(0x48010000 + (pin) * 4))

#define FS 44100
#define FRAMES 512		/* per DMA block, 11.6 ms */

/* ---- built-in tones: patterns (computed) and melodies (notes) ---- */
struct note { uint16_t hz, ms; };	/* 0 Hz = rest, 0 ms = end */

static const struct note n_doorbell[] = { { 784, 400 }, { 622, 700 }, { 0, 900 }, { 0, 0 } };
static const struct note n_clock[] = {
	{ 2093, 70 }, { 0, 60 }, { 2093, 70 }, { 0, 60 }, { 2093, 70 },
	{ 0, 60 }, { 2093, 70 }, { 0, 540 }, { 0, 0 } };
/* It distorted on the device with other notes: below 500 Hz and long ones above
 * 1000 Hz. These notes are known to be clean from the doorbell and the gong. */
static const struct note n_reminder[] = { { 659, 180 }, { 784, 450 }, { 0, 1400 }, { 0, 0 } };
static const struct note n_gong[] = { { 784, 700 }, { 659, 700 }, { 523, 1500 }, { 0, 600 }, { 0, 0 } };
static const struct note n_ok[] = { { 784, 110 }, { 988, 110 }, { 1319, 350 }, { 0, 430 }, { 0, 0 } };

const struct tone siren_tones[TONES] = {
	{ "alarm", "Alarm" },
	{ "fire", "Feuer" },
	{ "sweep", "Sirene" },
	{ "yelp", "Schnelle Sirene" },
	{ "hilo", "Martinshorn" },
	{ "beep", "Piepton" },
	{ "clock", "Wecker" },
	{ "doorbell", "T\303\274rklingel" },
	{ "knock", "T\303\274rklopfen" },
	{ "dog", "Bellender Hund" },
	{ "rooster", "Kr\303\244hender Hahn" },
	{ "gong", "Gong" },
	{ "reminder", "Erinnerung" },
	{ "ok", "Best\303\244tigung" },
};
enum { T_ALARM, T_FIRE, T_SWEEP, T_YELP, T_HILO, T_BEEP, T_CLOCK, T_DOORBELL,
       T_KNOCK, T_DOG, T_ROOSTER };
static const struct note *const melodies[TONES] = {	/* NULL = pattern */
	NULL, NULL, NULL, NULL, NULL, NULL, n_clock, n_doorbell, NULL, NULL,
	NULL, n_gong, n_reminder, n_ok };

/* Recordings: a quarter of the output rate, 4 bit per sample, pause after each
 * pass in samples as well, once = so many passes */
#define REC_RATE (FS / 4)
static const struct record {
	const uint8_t *data;
	uint32_t samples, pause;
	int once;
} records[] = {
	{ rec_dog, sizeof(rec_dog) * 2, REC_RATE * 35 / 100, 2 },
	{ rec_rooster, sizeof(rec_rooster) * 2, REC_RATE, 1 } };

static const struct record *record(int no)
{
	return no == T_DOG || no == T_ROOSTER ? &records[no - T_DOG] : NULL;
}

/* Knock, knock: a wooden door has a few low tones that die away at different speeds.
 * The small speaker hardly plays the lowest one, so the ones above it carry the
 * sound. Level in 1/1000 */
static const struct { uint16_t hz, ms, level; } door[] = {
	{ 290, 120, 200 }, { 440, 170, 350 }, { 690, 130, 350 }, { 1150, 60, 200 } };
#define KNOCK_LEN (FS * 13 / 10)
#define KNOCK_2ND (FS * 23 / 100)
#define KNUCKLE (FS * 6 / 1000)		/* noise of the hit itself */

int siren_find(const char *s)
{
	int i;

	for (i = 0; i < TONES; i++)
		if (!strcmp(s, siren_tones[i].key) ||
		    !strcmp(s, siren_tones[i].name))
			return i;
	i = snd_find(s);
	if (i >= 0)
		return TONES + i;
	/* an own tone may already have had an English name */
	for (i = 0; i < TONES; i++)
		if (english_is(s, siren_tones[i].name))
			return i;
	return -1;
}

const char *siren_name(int no, char *o, int ol)
{
	return no < TONES ? english(siren_tones[no].name, o, ol) :
			    own_tones[no - TONES].name;
}

static const int16_t sinq[65] = { 0,804,1608,2410,3212,4011,4808,5602,6393,7179,7962,8739,9512,10278,11039,11793,12539,13279,14010,14732,15446,16151,16846,17530,18204,18868,19519,20159,20787,21403,22005,22594,23170,23731,24279,24811,25329,25832,26319,26790,27245,27683,28105,28510,28898,29268,29621,29956,30273,30571,30852,31113,31356,31580,31785,31971,32137,32285,32412,32521,32609,32678,32728,32757,32767 };

static int sine_step(uint32_t i)	/* 256 steps */
{
	uint32_t q = i & 63;

	switch (i >> 6 & 3) {
	case 0: return sinq[q];
	case 1: return sinq[64 - q];
	case 2: return -sinq[q];
	default: return -sinq[64 - q];
	}
}

static int sine(uint32_t phase)
{
	int a = sine_step(phase >> 24), b = sine_step((phase >> 24) + 1);

	return a + (b - a) * (int)(phase >> 12 & 0xfff) / 4096;
}

/* Horn: the ear hears the low tone from its overtones, which the small speaker
 * plays much better than the tone itself. The sum stays just below 32767 */
static int horn(uint32_t phase)
{
	return (sine(phase) * 35 + sine(phase * 2) * 70 -
		sine(phase * 3) * 30 + sine(phase * 4) * 10) / 84;
}

/* The audio PLL can run from two sources:
 *   0: 38.4 MHz audio reference clock. It comes out of the WLAN part
 *      (CLK_REFCLK_AUD), so it only exists once that is powered up
 *   1: internal 32 MHz oscillator, less exact but always there
 * The amplifier of the sister model (TFA9882) only works with 32..48 kHz and
 * mutes itself otherwise, so the real rate is measured before the first tone. */
#define SOURCES 2

static int wait_clk(CLK_Src_Type clk)
{
	int i;

	for (i = 0; i < 20; i++) {
		if (CLK_GetClkStatus(clk) == SET)
			return 1;
		os_thread_sleep(os_msec_to_ticks(10));
	}
	return 0;
}

static int st_ref[SOURCES], st_hz[SOURCES];	/* for the diagnosis page */

static void aupll_44k1(int src)
{
	CLK_AupllConfig_Type c;
	CLK_Src_Type ref = src ? CLK_RC32M : CLK_REFCLK_AUD;

	memset(&c, 0, sizeof(c));
	c.refDiv = 0xa;
	c.fbDiv = src ? 42 : 0x23;	/* 32 MHz * 42 = 38.4 MHz * 35 */
	c.icp = 0;
	c.postDivPattern = 1;
	c.postDivModulo = 4;
	c.enaDither = DISABLE;
	c.fract = 0x8208;
	c.vcoClk_X2 = DISABLE;	/* ENABLE would double the sample rate */
	CLK_AupllDisable();
	if (src)
		CLK_RC32MEnable();
	else
		CLK_RefClkEnable(ref);
	st_ref[src] = wait_clk(ref);
	CLK_AupllRefClkSrc(ref);
	CLK_AupllEnable(&c);
	os_thread_sleep(os_msec_to_ticks(50));
}

static void reg_field(volatile uint32_t *reg, uint32_t field, uint32_t value)
{
	*reg = (*reg & ~field) | value;
}

/* What the amplifier expects: frames of two slots with 32 bit each, highest
 * bit first, the frame line is active during the whole left slot. The chip
 * makes both clocks. No interrupts, the DMA controller does the work. */
static void ssp1_format(void)
{
	reg_field(&SSCR0, SSCR0_BITS | SSCR0_FORMAT | SSCR0_SLOTS |
		  SSCR0_NO_RX_IRQ | SSCR0_NO_TX_IRQ | SSCR0_BIT29 | SSCR0_NET,
		  SSCR0_32BIT | SSCR0_PSP | SSCR0_2SLOTS | SSCR0_NO_RX_IRQ |
		  SSCR0_NET);
	reg_field(&SSCR1, SSCR1_IRQS | SSCR1_TX_LEVEL | SSCR1_RX_LEVEL |
		  SSCR1_SLAVE | SSCR1_BIT29,
		  SSCR1_TX_LEVEL_8 | SSCR1_RX_LEVEL_8);
	/* no delays and no dummy bits, the next frame follows at once */
	reg_field(&SSPSP, SSPSP_CLOCK_MODE | SSPSP_ACTIVE_HIGH | SSPSP_DELAYS |
		  SSPSP_WIDTH | SSPSP_BACK_TO_BACK,
		  SSPSP_WIDTH_32 | SSPSP_BACK_TO_BACK);
	/* both slots in use, for sending and receiving */
	reg_field(&SSTSA, 0xff, 3);
	reg_field(&SSRSA, 0xff, 3);
}

static void i2s_setup(int src)
{
	GPIO_PinMuxFun(GPIO_35, GPIO35_SSP1_CLK);
	GPIO_PinMuxFun(GPIO_36, GPIO36_SSP1_FRM);
	GPIO_PinMuxFun(GPIO_38, GPIO38_SSP1_TXD);
	GPIO_PinMuxFun(GPIO_39, GPIO39_SSP1_RXD);
	CLK_ModuleClkEnable(CLK_SSP1);
	SSCR0 &= ~SSCR0_SSE;
	ssp1_format();
	aupll_44k1(src);
	CLK_SSPClkSrc(CLK_SSP_ID_1, CLK_AUPLL);
	reg_field(&SSCR1, SSCR1_RWOT | SSCR1_TSRE, SSCR1_TSRE);
	SSCR0 |= SSCR0_SSE;
}

/* ---- DMA: two blocks, one plays while the other one is filled ---- */
static uint32_t pcm[2][FRAMES * 2];
static mdev_t *dma;
static int dma_running;

/* figures for the diagnosis page */
static uint32_t st_blocks, st_ms;
static int st_plays, st_errors, st_flash;
static volatile int st_result;	/* 0 nothing played yet, 1 ok, -1 error */

static int dma_open(void)
{
	if (dma_drv_init() != WM_SUCCESS)
		return -1;
	CLK_ModuleClkEnable(CLK_DMA);
	dma = dma_drv_open();
	dma_running = 0;
	return dma ? 0 : -1;
}

static void dma_shut(void)
{
	if (dma)
		dma_drv_close(dma);
	dma = NULL;
	dma_running = 0;
}

/* waits until the running block has been played */
static int dma_wait(void)
{
	if (!dma_running)
		return 0;
	dma_running = 0;
	return dma_drv_wait_for_transfer_complete(dma,
			os_msec_to_ticks(200)) == WM_SUCCESS ? 0 : -1;
}

static int dma_play(const uint32_t *block)
{
	static dma_config_t c;

	if (dma_wait() < 0)
		return -1;
	c.dma_cfg.srcDmaAddr = (uint32_t)block;
	c.dma_cfg.destDmaAddr = (uint32_t)&SSDR;
	c.dma_cfg.transfType = DMA_MEM_TO_PER;
	c.dma_cfg.burstLength = DMA_ITEM_8;
	c.dma_cfg.srcAddrInc = DMA_ADDR_INC;
	c.dma_cfg.destAddrInc = DMA_ADDR_NOCHANGE;
	c.dma_cfg.transfWidth = DMA_TRANSF_WIDTH_32;
	c.dma_cfg.transfLength = sizeof(pcm[0]);
	c.perDmaInter = DMA_PER13_SSP1_TX;
	if (dma_drv_transfer(dma, &c) != WM_SUCCESS)
		return -1;
	dma_running = 1;
	return 0;
}

/* plays silence and measures the sample rate, 0 if nothing moves */
static int measure(void)
{
	uint32_t t0 = 0, ms;
	int i;

	memset(pcm, 0, sizeof(pcm));
	for (i = 0; i < 14; i++) {
		if (dma_play(pcm[i & 1]) < 0) {
			dma_shut();
			return 0;
		}
		if (i == 2)	/* the start-up is over */
			t0 = os_ticks_to_msec(os_ticks_get());
	}
	ms = os_ticks_to_msec(os_ticks_get()) - t0;
	if (dma_wait() < 0)
		dma_shut();
	return ms ? (int)(11u * FRAMES * 1000 / ms) : 0;
}

static int rate_ok(int hz)
{
	return hz > FS * 95 / 100 && hz < FS * 105 / 100;
}

/* sets up the output once and picks a clock source that gives 44.1 kHz */
static int source = -1;

static int prepare(void)
{
	int s;

	for (s = 0; source < 0 && s < SOURCES; s++) {
		i2s_setup(s);
		if (!dma && dma_open() < 0)
			return -1;
		st_hz[s] = measure();
		wmprintf("[audio] Taktquelle %d: bereit %d, %d Hz\r\n", s,
			 st_ref[s], st_hz[s]);
		if (rate_ok(st_hz[s]))
			source = s;
	}
	return source < 0 ? -1 : 0;
}

static os_mutex_t start_mutex;

void audio_init(void)
{
	/* the output is set up later: see prepare(), it needs the WLAN part */
	if (os_mutex_create(&start_mutex, "sound", OS_MUTEX_INHERIT) !=
	    WM_SUCCESS)
		wmprintf("[audio] kein Speicher\r\n");
}

/* ---- tone generator ---- */
static volatile int run;
static volatile int stop_req;
static int tone_no, tone_secs, tone_vol;
#define TONE_STREAM (TONES + SND_SLOTS)	/* sound from the network */
static volatile uint32_t played;	/* samples of the running tone */
/* an alarm that goes on after an announcement, secs = 0: none */
static struct { int no, vol; volatile int secs; } resume;
/* alarm clock: samples until it is as loud as it should be, 0 = another tone */
static volatile uint32_t rise;
#define RISE (60 * FS)
static os_thread_t siren_thread;
static os_thread_stack_define(siren_stack, 3072);
static os_semaphore_t siren_sem;

/* where the running tone is */
static struct {
	uint32_t phase;
	int note;		/* melody: index and samples played of it */
	uint32_t pos;
	uint32_t own_pos;	/* own tone, recording: next sample */
	int16_t last[3];	/* samples before the block, fill_half() */
	int level;		/* pattern: 0..RAMP */
	int value, step;	/* recording: decoder */
	int16_t near[4];	/* and its last samples */
	uint32_t noise;
} gen;

#define RAMP 220	/* 5 ms: tones of a pattern start and end without a click */

/* frequency in Hz (0 = silence) of a pattern at sample n */
static int pattern_freq(int no, uint32_t n)
{
	uint32_t ms = n / 441 * 10 + n % 441 * 10 / 441, p;

	switch (no) {
	case T_FIRE:		/* temporal-3: 3x 0.5 s on/off, 1.5 s off */
		p = ms % 4000;
		return p < 3000 && p % 1000 < 500 ? 3100 : 0;
	case T_SWEEP:		/* 500 -> 1500 Hz in 1 s */
		return 500 + ms % 1000;
	case T_YELP:		/* up and down between 600 and 1500 Hz */
		p = ms % 360;
		return 600 + (p < 180 ? p : 360 - p) * 5;
	case T_HILO:		/* a' and d'' as the German police */
		return ms % 1500 < 750 ? 440 : 587;
	case T_BEEP:
		return ms % 300 < 150 ? 2400 : 0;
	default:		/* two-tone 960/770 Hz, 0.4 s each */
		return ms % 800 < 400 ? 960 : 770;
	}
}

/* sample n of a pattern */
static int pattern_sample(uint32_t n)
{
	int f = pattern_freq(tone_no, n), s;
	static int hz;

	if (f) {
		hz = f;
		gen.level += gen.level < RAMP;
	} else if (gen.level) {		/* the last tone fades out */
		gen.level--;
	}
	if (!gen.level)
		return 0;
	gen.phase += (uint32_t)hz * 97392;	/* 2^32 / FS */
	s = tone_no == T_HILO ? horn(gen.phase) : sine(gen.phase);
	return s * gen.level / RAMP;
}

#define NOTE_LEN(m) ((uint32_t)(m) * 441 / 10)

/* samples of one pass */
static uint32_t once_len(void)
{
	const struct record *r = record(tone_no);
	const struct note *m;
	uint32_t n = 0;

	if (tone_no >= TONES)
		return own_tones[tone_no - TONES].samples * 2;
	if (r)
		return (r->samples + r->pause) * 4 * r->once;
	if (tone_no == T_KNOCK)
		return KNOCK_LEN;
	m = melodies[tone_no];
	if (!m)
		return (tone_no == T_FIRE ? 4 : 3) * FS;
	for (; m->ms; m++)
		n += NOTE_LEN(m->ms);
	return n;
}

/* 32768 at the start of a note, falls faster at first, 0 at its end */
static int fade(uint32_t left, uint32_t len)
{
	uint32_t x = left * 32768 / len;	/* a note has less than 2.9 s */

	return x * x / 32768;
}

/* next sample of a melody: notes that fade out like a bell */
static int melody_sample(const struct note *m)
{
	uint32_t len;
	int env;

	while (gen.pos >= (len = NOTE_LEN(m[gen.note].ms))) {
		gen.pos = 0;
		gen.phase = 0;
		if (!m[++gen.note].ms)
			gen.note = 0;
	}
	env = fade(len - gen.pos, len);
	if (tone_no == T_CLOCK) {	/* short beeps, full for the first half */
		env = (len - gen.pos) * 65536 / len;
		if (env > 32768)
			env = 32768;
	}
	if (gen.pos < 200)	/* no click at the start */
		env = env * (int)gen.pos / 200;
	gen.pos++;
	if (!m[gen.note].hz)
		return 0;
	gen.phase += (uint32_t)m[gen.note].hz * 97392;	/* 2^32 / FS */
	return sine(gen.phase) * env / 32768;
}

/* sample n of a pass */
static int knock_sample(uint32_t n)
{
	uint32_t len;
	int i, env, s = 0;

	if (n >= KNOCK_2ND)
		n -= KNOCK_2ND;
	for (i = 0; i < 4; i++) {
		len = NOTE_LEN(door[i].ms);
		if (n >= len)
			continue;
		env = fade(len - n, len);
		env = env * env / 32768;
		s += sine(n * door[i].hz * 97392) * env / 32768 *
		     door[i].level / 1000;
	}
	if (n < KNUCKLE) {
		gen.noise = gen.noise * 1664525 + 1013904223;
		s += (int)(gen.noise >> 19) * fade(KNUCKLE - n, KNUCKLE) / 32768;
		s -= 4096 * fade(KNUCKLE - n, KNUCKLE) / 32768;
	}
	return s > 32767 ? 32767 : s < -32767 ? -32767 : s;
}

/* the next samples of an own tone, from the start again after its end */
static void read_own(int16_t *in)
{
	uint32_t total = own_tones[tone_no - TONES].samples, k;
	int i = 0;

	while (i < FRAMES / 2) {
		if (gen.own_pos >= total)
			gen.own_pos = 0;	/* again from the start */
		k = total - gen.own_pos;
		if (k > (uint32_t)(FRAMES / 2 - i))
			k = FRAMES / 2 - i;
		if (!total || snd_read(tone_no - TONES, gen.own_pos, in + i,
				       k) < 0) {
			st_flash += total != 0;	/* 0 = just deleted */
			memset(in + i, 0, (FRAMES / 2 - i) * 2);
			break;
		}
		gen.own_pos += k;
		i += k;
	}
}

static int clip(int s)
{
	return s > 32767 ? 32767 : s < -32768 ? -32768 : s;
}

/* the next sample of a recording (IMA ADPCM), silence in the pause */
static int record_next(const struct record *r)
{
	uint32_t at = gen.own_pos++;
	int code, s, d;

	if (gen.own_pos >= r->samples + r->pause)
		gen.own_pos = 0;	/* again from the start */
	if (!at)
		gen.value = gen.step = 0;
	if (at >= r->samples)
		return 0;
	code = r->data[at / 2] >> (at % 2 * 4) & 15;
	s = adpcm_steps[gen.step];
	d = (s >> 3) + (code & 4 ? s : 0) + (code & 2 ? s >> 1 : 0) +
	    (code & 1 ? s >> 2 : 0);
	gen.value = clip(gen.value + (code & 8 ? -d : d));
	gen.step += code & 4 ? ((code & 3) + 1) * 2 : -1;
	if (gen.step < 0)
		gen.step = 0;
	if (gen.step > 88)
		gen.step = 88;
	return gen.value;
}

/* doubles the rate with a curve through the four samples around */
static void read_record(int16_t *in)
{
	int16_t *a = gen.near;
	int i;

	for (i = 0; i < FRAMES / 2; i += 2) {
		memmove(a, a + 1, 3 * sizeof(*a));
		a[3] = record_next(record(tone_no));
		in[i] = a[1];
		in[i + 1] = clip((9 * (a[1] + a[2]) - a[0] - a[3]) / 16);
	}
}

/* plays samples of half the rate, made to fit the speaker. Every other one is
 * calculated from the four around it, that keeps the high tones of speech */
static void fill_half(uint32_t *out, int16_t *in, int amp)
{
	int16_t *a = gen.last;
	int i, s;

	speaker_shape(in, FRAMES / 2);
	for (i = 0; i < FRAMES / 2; i++) {
		s = a[1] * amp / 32767;
		*out++ = (uint32_t)s << 16;
		*out++ = (uint32_t)s << 16;
		s = clip((9 * (a[1] + a[2]) - a[0] - in[i]) / 16) * amp / 32767;
		*out++ = (uint32_t)s << 16;
		*out++ = (uint32_t)s << 16;
		a[0] = a[1];
		a[1] = a[2];
		a[2] = in[i];
	}
}

/* fills one block from sample n on */
static void fill(uint32_t *out, uint32_t n, int amp)
{
	static int16_t in[FRAMES / 2];
	int i, s;

	if (tone_no >= TONES || record(tone_no)) {
		if (tone_no >= TONES)
			read_own(in);
		else
			read_record(in);
		fill_half(out, in, amp);
		return;
	}
	for (i = 0; i < FRAMES; i++, n++) {
		if (melodies[tone_no]) {
			s = melody_sample(melodies[tone_no]);
		} else if (tone_no == T_KNOCK) {
			s = knock_sample(n % KNOCK_LEN);
		} else {
			s = pattern_sample(n);
		}
		s = s * amp / 32767;
		*out++ = (uint32_t)s << 16;
		*out++ = (uint32_t)s << 16;
	}
}

/* ends the tone after another "left" samples of the block, without a click */
static void fade_end(uint32_t *out, uint32_t left)
{
	uint32_t i, k;
	int s;

	for (i = 0; i < FRAMES; i++, out += 2) {
		k = left > i ? left - i : 0;
		if (k >= 256)
			continue;
		s = (int16_t)(out[0] >> 16) * (int)k / 256;
		out[0] = out[1] = (uint32_t)s << 16;
	}
}

/* 1 = goes on, 0 = the stream is over */
static int fill_stream(uint32_t *out)
{
	static int16_t in[FRAMES / 2];

	if (stream_read(in, FRAMES / 2) < 0)
		return 0;
	/* the volume can be changed while it plays */
	fill_half(out, in, cfg.volume * night_percent(cfg.night_vol));
	return 1;
}

static int play(void)
{
	int net = tone_no == TONE_STREAM;
	uint32_t total = net ? 0 : tone_secs > 0 ? (uint32_t)tone_secs * FS :
						   once_len();
	uint32_t n, t0, blocks = 0;
	int b = 0, amp = tone_vol * 100;	/* 10000 of 32767, the speaker
							 * distorts above that */

	if (prepare() < 0 || (!dma && dma_open() < 0))
		return -1;
	memset(&gen, 0, sizeof(gen));
	speaker_reset();
	t0 = os_ticks_to_msec(os_ticks_get());
	for (n = 0; (net || n < total) && !stop_req; n += FRAMES) {
		played = n;
		if (net) {
			if (!fill_stream(pcm[b]))
				break;
		} else {
			/* from a tenth to the whole in a minute */
			fill(pcm[b], n, n < rise ? amp / 10 + (int)((uint64_t)
			     (amp - amp / 10) * n / rise) : amp);
			if (total - n < FRAMES + 256)
				fade_end(pcm[b], total - n);
		}
		if (dma_play(pcm[b]) < 0)
			return -1;
		b ^= 1;
		blocks++;
	}
	memset(pcm[b], 0, sizeof(pcm[b]));	/* end with silence */
	if (dma_play(pcm[b]) < 0 || dma_wait() < 0)
		return -1;
	st_ms = os_ticks_to_msec(os_ticks_get()) - t0;
	st_blocks = blocks + 1;
	return 0;
}

/* plays the tone, with a second try if the output does not run */
static int play_safe(void)
{
	int rc;

	st_plays++;
	rc = play();
	if (rc < 0) {
		/* set everything up again and try once more */
		wmprintf("[audio] kein Takt, neuer Versuch\r\n");
		st_errors++;
		dma_shut();
		source = -1;
		rc = play();
		if (rc < 0) {
			st_errors++;
			dma_shut();
			source = -1;
		}
	}
	st_result = rc < 0 ? -1 : 1;
	if (rc == 0 && st_blocks > 40 && !rate_ok(audio_rate()))
		source = -1;	/* measure again next time */
	return rc;
}

static void siren_main(os_thread_arg_t arg)
{
	int net;

	while (1) {
		os_semaphore_get(&siren_sem, OS_WAIT_FOREVER);
		run = 1;
		/* start() may already have put in the next one afterwards */
		net = tone_no == TONE_STREAM;
		play_safe();
		if (net) {
			stream_closed();
			if (resume.secs > 0 && !stop_req) {
				tone_no = resume.no;
				tone_vol = resume.vol;
				tone_secs = resume.secs;
				resume.secs = 0;
				rise = rise != 0;	/* is loud already */
				play_safe();
			}
		}
		run = 0;
		stop_req = 0;
		ha_state_changed();
	}
}

int audio_result(void)
{
	return st_result;
}

/* sample rate of the last tone in Hz, 0 = nothing played yet */
int audio_rate(void)
{
	return st_ms ? (int)((uint64_t)st_blocks * FRAMES * 1000 / st_ms) : 0;
}

/* text for the diagnosis page */
int audio_diag(char *o, int ol)
{
	return snprintf(o, ol,
		"[Ton]\nErgebnis %d, Starts %d, Fehler %d, Lesefehler %d\n"
		"letzter Ton: %lu Bloecke in %lu ms, Takt etwa %d Hz (Soll %d)\n"
		"Quelle %d; WLAN-Takt: bereit %d, %d Hz; intern: bereit %d, "
		"%d Hz\n"
		"SSCR0 %08lx SSCR1 %08lx SSSR %08lx SSPSP %08lx\n"
		"SSTSA %08lx AUPLL %08lx %08lx Quelle %08lx Tor %08lx Status %08lx "
		"%08lx\n"
		"Pins 35:%lx 36:%lx 38:%lx 39:%lx 47:%d\n",
		st_result, st_plays, st_errors, st_flash, (unsigned long)st_blocks,
		(unsigned long)st_ms, audio_rate(), FS,
		source, st_ref[0], st_hz[0], st_ref[1], st_hz[1],
		(unsigned long)SSCR0, (unsigned long)SSCR1, (unsigned long)SSSR,
		(unsigned long)SSPSP, (unsigned long)SSTSA,
		(unsigned long)PMU_REG(0x78), (unsigned long)PMU_REG(0xb0),
		(unsigned long)PMU_REG(0xdc), (unsigned long)PMU_REG(0x7c),
		(unsigned long)PMU_REG(0x118), (unsigned long)PMU_REG(0x28),
		(unsigned long)PINMUX_REG(35), (unsigned long)PINMUX_REG(36),
		(unsigned long)PINMUX_REG(38), (unsigned long)PINMUX_REG(39),
		GPIO_ReadPinLevel(GPIO_47) == GPIO_IO_HIGH);
}

/* ends the running tone and starts another one */
static void start(int no, int seconds, int volume, uint32_t r)
{
	static int started;
	int i;

	if (run) {
		stop_req = 1;
		for (i = 0; run && i < 100; i++)
			os_thread_sleep(os_msec_to_ticks(10));
	}
	played = 0;
	tone_no = no;
	tone_secs = seconds;
	tone_vol = volume;
	rise = r;
	if (!started) {
		if (os_semaphore_create(&siren_sem, "siren") != WM_SUCCESS)
			return;
		os_semaphore_get(&siren_sem, OS_NO_WAIT);
		os_thread_create(&siren_thread, "siren", siren_main, NULL,
				 &siren_stack, OS_PRIO_1);
		started = 1;
	}
	stop_req = 0;
	run = 1;	/* report ON at once */
	os_semaphore_put(&siren_sem);
}

static void launch(int no, int seconds, int volume, uint32_t r)
{
	os_mutex_get(&start_mutex, OS_WAIT_FOREVER);
	resume.secs = 0;
	start(no, seconds, volume, r);
	os_mutex_put(&start_mutex);
}

void siren_start(const char *tone, int seconds, int volume)
{
	int no = siren_find(tone);

	if (no < 0)
		no = T_ALARM;
	/* alarm patterns sound for 60 s, melodies and own tones once */
	if (seconds == 0 && no <= T_CLOCK)
		seconds = 60;
	if (volume < 0 || volume > 100) {
		volume = cfg.volume;
		/* quieter at night, but never an alarm */
		if (no > T_CLOCK || no == T_BEEP)
			volume = volume * night_percent(cfg.night_vol) / 100;
	}
	launch(no, seconds > 600 ? 600 : seconds, volume, 0);
}

void siren_wake(const char *tone, int seconds, int volume)
{
	int no = siren_find(tone);

	launch(no < 0 ? T_CLOCK : no, seconds, volume, RISE);
}

/* plays the stream of stream.c. A running alarm goes on after an
 * announcement for the rest of its time. */
void audio_stream(int announce)
{
	int left;

	os_mutex_get(&start_mutex, OS_WAIT_FOREVER);
	if (!announce) {
		resume.secs = 0;
	} else if (run && !stop_req && tone_no != TONE_STREAM &&
		   (tone_no <= T_CLOCK || rise)) {
		left = tone_secs - (int)(played / FS);
		resume.no = tone_no;
		resume.vol = tone_vol;
		resume.secs = tone_secs > 0 && left > 0 ? left : 0;
	}
	start(TONE_STREAM, 0, 0, resume.secs > 0 ? rise : 0);
	os_mutex_put(&start_mutex);
}

/* ends everything that sounds */
void siren_stop(void)
{
	resume.secs = 0;
	stream_stop();
	if (run)
		stop_req = 1;
}

int siren_active(void)
{
	return run && (tone_no != TONE_STREAM || resume.secs > 0);
}
