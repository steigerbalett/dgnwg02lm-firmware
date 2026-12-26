/* Sound for the small speaker of the gateway: speech, music, own tones and
 * recordings go through here. Three steps, integers only (there is no FPU code):
 *
 * 1. High pass, 360 Hz, 24 dB per octave. The speaker cannot play the bass, it
 *    only moves the cone a lot and distorts everything else.
 * 2. Flatter: the gateway played sines, a phone recorded them. Around 900 Hz
 *    the speaker is too loud (4 dB less), above 2 kHz too quiet (4 dB more).
 *    The consonants are up there, they make speech clear.
 * 3. Louder by 9 dB, with a limiter that looks 3 ms ahead: a loud spot is turned
 *    down before it arrives, so nothing is ever cut off. Quiet speech gets
 *    clearer, music that is loud already stays about as loud as it is.
 *
 * The mono samples have a rate of 22050 Hz. They come out 64 samples later. */
#include <string.h>
#include "dgw.h"

#define PART 64			/* 2.9 ms, the look-ahead */
#define ONE 4096		/* gain 1 */
#define GAIN (ONE * 45 / 16)	/* 9 dB */
#define TOP 32000		/* room for the values between the samples */
#define RELEASE 50		/* parts, 150 ms until most of the gain is back */

#define STAGES 4

/* values * 2^28, a0 = 1: Butterworth of order 4 in two stages, then a dip (900 Hz,
 * -4 dB, Q 0.9) and a shelf (2200 Hz, +4 dB) */
static const struct { int32_t b0, b1, b2, a1, a2; } stage[STAGES] = {
	{ 244589764, -489179529, 244589764, -487890336, 222033266 },
	{ 257633762, -515267523, 257633762, -513909577, 248190013 },
	{ 253508883, -441064622, 202468543, -441064622, 187541970 },
	{ 385497933, -473628396, 174380209, -282924397, 100738687 } };

static struct {
	int32_t x[STAGES][2], y[STAGES][2];	/* samples * 2^10 */
	int32_t wait[PART];
	int gain, limit;	/* at the end of the last part, for the waiting one */
} st;

void speaker_reset(void)
{
	memset(&st, 0, sizeof(st));
	st.gain = st.limit = GAIN;
}

static int32_t filter(int32_t x)
{
	int32_t *px, *py;
	int64_t s;
	int i;

	x *= 1024;
	for (i = 0; i < STAGES; i++) {
		px = st.x[i];
		py = st.y[i];
		s = (int64_t)stage[i].b0 * x + (int64_t)stage[i].b1 * px[0] +
		    (int64_t)stage[i].b2 * px[1] -
		    (int64_t)stage[i].a1 * py[0] - (int64_t)stage[i].a2 * py[1];
		px[1] = px[0];
		px[0] = x;
		py[1] = py[0];
		x = py[0] = (int32_t)(s >> 28);
	}
	return x / 1024;
}

/* n = a multiple of PART */
void speaker_shape(int16_t *in, int n)
{
	static int32_t new[PART];	/* only the sound thread calls this */
	int i, peak, limit, end;

	for (; n >= PART; n -= PART, in += PART) {
		peak = 1;
		for (i = 0; i < PART; i++) {
			new[i] = filter(in[i]);
			if (new[i] > peak)
				peak = new[i];
			if (-new[i] > peak)
				peak = -new[i];
		}
		limit = TOP * ONE / peak;	/* 131072000, fits */
		if (limit > GAIN)
			limit = GAIN;
		/* where the gain has to be when the new part begins */
		end = st.gain + (GAIN - st.gain + RELEASE - 1) / RELEASE;
		if (end > st.limit)
			end = st.limit;
		if (end > limit)
			end = limit;
		for (i = 0; i < PART; i++)
			in[i] = st.wait[i] * (st.gain + (end - st.gain) * i / PART) /
				ONE;
		memcpy(st.wait, new, sizeof(new));
		st.gain = end;
		st.limit = limit;
	}
}
