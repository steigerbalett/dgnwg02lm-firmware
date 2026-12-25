/* Sound for the small speaker of the gateway: speech, music, own tones and
 * recordings go through here. Two steps, integers only (there is no FPU code):
 *
 * 1. High pass, 300 Hz, 24 dB per octave. The speaker cannot play the bass, it
 *    only moves the cone a lot and distorts everything else.
 * 2. Louder by 6 dB, with a limiter that looks 3 ms ahead: a loud spot is turned
 *    down before it arrives, so nothing is ever cut off. Quiet speech gets
 *    clearer, music that is loud already stays as it is.
 *
 * The mono samples have a rate of 22050 Hz. They come out 64 samples later. */
#include <string.h>
#include "dgw.h"

#define PART 64			/* 2.9 ms, the look-ahead */
#define ONE 4096		/* gain 1 */
#define GAIN (2 * ONE)
#define TOP 32000		/* room for the values between the samples */
#define RELEASE 50		/* parts, 150 ms until most of the gain is back */

/* Butterworth of order 4 in two stages, values * 2^28, a0 = 1 */
static const struct { int32_t b0, b1, a1, a2; } stage[2] = {
	{ 248354592, -496709183, -495800617, 229182293 },
	{ 259467482, -518934964, -517985743, 251448729 } };	/* b2 = b0 */

static struct {
	int32_t x[2][2], y[2][2];	/* samples * 2^10 */
	int32_t wait[PART];
	int gain, limit;	/* at the end of the last part, for the waiting one */
} st;

void speaker_reset(void)
{
	memset(&st, 0, sizeof(st));
	st.gain = st.limit = GAIN;
}

static int32_t high_pass(int32_t x)
{
	int32_t *px, *py;
	int64_t s;
	int i;

	x *= 1024;
	for (i = 0; i < 2; i++) {
		px = st.x[i];
		py = st.y[i];
		s = (int64_t)stage[i].b0 * ((int64_t)x + px[1]) +
		    (int64_t)stage[i].b1 * px[0] -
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
			new[i] = high_pass(in[i]);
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
