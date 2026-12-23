/* RGB LED ring: GPT3 PWM on GPIO19 (CH2), GPIO20 (CH3), GPIO21 (CH4).
 * Period 32000 counts, on = v * 32000 / 255. Two hardware variants exist:
 *   order 0: CH2 = green, CH3 = blue, CH4 = red
 *   order 1: CH2 = green, CH3 = red,  CH4 = blue  (default, seen on hardware)
 */
#include <string.h>
#include <stdio.h>
#include <mdev_gpt.h>
#include <mdev_pinmux.h>
#include "dgw.h"

#define PWM_PERIOD 32000

static mdev_t *gpt;
static os_mutex_t led_mutex;
struct led_state led_state = { 0, 255, 255, 255, 255, 0, 0 };
static volatile int status_mode;
static volatile int warn_on, paused;
static volatile uint32_t lit_at;	/* when the ring was last on, 0 = long ago */

static void pwm_ch(int ch, uint8_t v)
{
	uint32_t on = (uint32_t)v * PWM_PERIOD / 255;
	uint32_t off = (uint32_t)(255 - v) * PWM_PERIOD / 255;

	gpt_drv_pwm(gpt, (GPT_ChannelNumber_Type)ch, on, off);
}

void led_set_rgb(uint8_t r, uint8_t g, uint8_t b)
{
	if (!gpt)
		return;
	os_mutex_get(&led_mutex, OS_WAIT_FOREVER);
	gpt_drv_stop(gpt);
	pwm_ch(GPT_CH_2, g);
	if (cfg.led_order == 1) {
		pwm_ch(GPT_CH_3, r);
		pwm_ch(GPT_CH_4, b);
	} else {
		pwm_ch(GPT_CH_3, b);
		pwm_ch(GPT_CH_4, r);
	}
	gpt_drv_start(gpt);
	os_mutex_put(&led_mutex);
}

/* ---- effects ---- */
const struct led_effect led_effects[] = {
	{ "steady", "Dauerlicht" },
	{ "blink", "Blinken" },
	{ "fast", "Schnelles Blinken" },
	{ "flash", "Flash" },
	{ "pulse", "Pulsieren" },
	{ "sos", "SOS" },
	{ NULL, NULL }
};

int led_effect_find(const char *s)
{
	int i;

	for (i = 0; led_effects[i].key; i++)
		if (!strcmp(s, led_effects[i].key) ||
		    english_is(s, led_effects[i].name))
			return i;
	return -1;
}

/* for Home Assistant the rainbow is an effect like the others */
void led_effect_set(const char *s)
{
	int rainbow = english_is(s, LED_RAINBOW_NAME);
	int fx = rainbow ? 0 : led_effect_find(s);

	if (fx < 0)
		return;
	led_state.rainbow = rainbow;
	led_state.fx = fx;
}

const char *led_effect_name(void)
{
	return led_state.rainbow ? LED_RAINBOW_NAME : led_effects[led_state.fx].name;
}

/* brightness of the effect at time ms after its start */
int led_effect_level(int fx, uint32_t ms)
{
	/* one digit per 200 ms: ... --- ... and a pause */
	static const char sos[] = "10101000" "11101110111000" "10101" "0000000";
	uint32_t p;

	switch (fx) {
	case 1:
		return ms % 500 < 250 ? 255 : 0;
	case 2:
		return ms % 240 < 120 ? 255 : 0;
	case 3:		/* one short flash per second */
		return ms % 1000 < 60 ? 255 : 0;
	case 4:		/* 2.4 s up and down; squared, so it looks even */
		p = ms % 2400;
		p = (p < 1200 ? p : 2400 - p) * 255 / 1200;
		p = p * p / 255;
		return p < 3 ? 3 : (int)p;
	case 5:
		return sos[ms / 200 % (sizeof(sos) - 1)] == '1' ? 255 : 0;
	default:
		return 255;
	}
}

/* color of the rainbow at time ms after its start: once around in 10 s */
void led_rainbow(uint32_t ms, uint8_t rgb[3])
{
	uint32_t p = ms % 10000 * 1536 / 10000;
	uint8_t up = p & 255, down = 255 - up;

	switch (p >> 8) {
	case 0: rgb[0] = 255; rgb[1] = up; rgb[2] = 0; break;
	case 1: rgb[0] = down; rgb[1] = 255; rgb[2] = 0; break;
	case 2: rgb[0] = 0; rgb[1] = 255; rgb[2] = up; break;
	case 3: rgb[0] = 0; rgb[1] = down; rgb[2] = 255; break;
	case 4: rgb[0] = up; rgb[1] = 0; rgb[2] = 255; break;
	default: rgb[0] = 255; rgb[1] = 0; rgb[2] = down; break;
	}
}

/* ---- a signal: some seconds, then everything as before ---- */
static struct signal { uint8_t rgb[3]; int rainbow, fx, bri; uint32_t from, ms; }
	sig;	/* ms = 0: none, under sig_mutex */
static os_mutex_t sig_mutex;

static int hexdigit(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' &&
	       (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

/* a German name or RRGGBB, with or without # */
static int color_find(const char *s, struct signal *o)
{
	static const struct { const char *name; uint32_t rgb; } t[] = {
		{ "rot", 0xff0000 }, { "gr\303\274n", 0x00ff00 },
		{ "gruen", 0x00ff00 }, { "blau", 0x0000ff },
		{ "gelb", 0xffb400 }, { "orange", 0xff5000 },
		{ "hellblau", 0x00b4ff }, { "violett", 0xb400ff },
		{ "lila", 0xb400ff }, { "rosa", 0xff3c78 },
		{ "wei\303\237", 0xffffff }, { "weiss", 0xffffff },
		{ "red", 0xff0000 }, { "green", 0x00ff00 },
		{ "blue", 0x0000ff }, { "yellow", 0xffb400 },
		{ "light blue", 0x00b4ff }, { "purple", 0xb400ff },
		{ "pink", 0xff3c78 }, { "white", 0xffffff } };
	char l[16];
	uint32_t v = 0;
	unsigned i;

	for (i = 0; s[i] && i < sizeof(l) - 1; i++)
		l[i] = s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i];
	l[i] = 0;
	o->rainbow = !strcmp(l, "regenbogen") || !strcmp(l, "rainbow");
	if (o->rainbow)
		return 0;
	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		if (!strcmp(l, t[i].name))
			break;
	if (i < sizeof(t) / sizeof(t[0])) {
		v = t[i].rgb;
	} else {
		s += *s == '#';
		for (i = 0; i < 6; i++) {
			if (hexdigit(s[i]) < 0)
				return -1;
			v = v << 4 | hexdigit(s[i]);
		}
		if (s[6])
			return -1;
	}
	o->rgb[0] = v >> 16;
	o->rgb[1] = v >> 8;
	o->rgb[2] = v;
	return 0;
}

/* seconds 0 = 10, bri in percent, < 0 = full; color "" ends a signal */
int led_signal(const char *color, const char *fx, int seconds, int bri)
{
	struct signal n;

	memset(&n, 0, sizeof(n));
	if (color[0]) {
		if (color_find(color, &n) < 0)
			return -1;
		n.fx = fx[0] ? led_effect_find(fx) : 1;	/* 1 = blinking */
		if (n.fx < 0)
			return -1;
		n.bri = bri < 0 || bri > 100 ? 255 : bri * 255 / 100;
		n.ms = cfg_int(seconds > 0 ? seconds : 10, 1, 3600) * 1000;
		n.from = os_ticks_to_msec(os_ticks_get());
	}
	os_mutex_get(&sig_mutex, OS_WAIT_FOREVER);
	sig = n;
	os_mutex_put(&sig_mutex);
	return 0;
}

void led_warn(int on)
{
	warn_on = on;
}

void led_pause(int on)
{
	paused = on;
}

static volatile int wake_level;

void led_wake(int level)
{
	wake_level = level;
}

/* the ring with the sunrise of the alarm clock: first a dim red, then a warm
 * white. It never makes the light darker that is on anyway. */
static uint32_t sunrise(uint32_t rgb, int l)
{
	int r = rgb >> 16, g = rgb >> 8 & 255, b = rgb & 255;
	int g2 = l * l / 255 * 160 / 255, b2 = l * l / 255 * l / 255 * 70 / 255;

	return (uint32_t)(r > l ? r : l) << 16 | (g > g2 ? g : g2) << 8 |
	       (b > b2 ? b : b2);
}

/* has the ring been on in the last second? */
int led_lit(void)
{
	uint32_t t = lit_at;

	return t && os_ticks_to_msec(os_ticks_get()) - t < 1000;
}

static uint32_t shine(const uint8_t *rgb, int rainbow, int fx, int bri,
		      uint32_t ms)
{
	int s = bri * led_effect_level(fx, ms) / 255;
	uint8_t c[3] = { rgb[0], rgb[1], rgb[2] };

	if (rainbow)
		led_rainbow(ms, c);
	return (uint32_t)(c[0] * s / 255) << 16 | (c[1] * s / 255) << 8 |
	       (c[2] * s / 255);
}

static volatile int apply_req;
static volatile uint32_t save_at;	/* != 0: led_state changed, save soon */

/* keeps the light the same across a reboot: "on bri r g b fx rainbow" */
void led_restore(void)
{
	char b[48];
	int on, bri, r, g, b_, fx, rb;

	if (psm_get_single("dgw", "led", b, sizeof(b)) != WM_SUCCESS)
		return;
	if (sscanf(b, "%d %d %d %d %d %d %d", &on, &bri, &r, &g, &b_, &fx, &rb)
	    != 7)
		return;
	led_state.on = on != 0;
	led_state.bri = bri < 0 ? 0 : bri > 255 ? 255 : bri;
	led_state.r = r & 0xff;
	led_state.g = g & 0xff;
	led_state.b = b_ & 0xff;
	led_state.fx = (fx >= 0 && led_effects[fx].key) ? fx : 0;
	led_state.rainbow = rb != 0;
}

static void led_save(void)
{
	char b[48];

	snprintf(b, sizeof(b), "%d %d %d %d %d %d %d", led_state.on,
		 led_state.bri, led_state.r, led_state.g, led_state.b,
		 led_state.fx, led_state.rainbow);
	psm_set_single("dgw", "led", b);
}

/* The LED thread does the work, so it is the only one that drives the ring. */
void led_apply(void)
{
	apply_req = 1;
	save_at = os_ticks_to_msec(os_ticks_get()) | 1;
}

/* status effects show while the user light is off */
static os_thread_t led_thread;
static os_thread_stack_define(led_stack, 2048);	/* psm needs a lot */

static void led_main(os_thread_arg_t arg)
{
	static const uint8_t red[3] = { 255, 0, 0 };
	uint32_t now, t0 = 0, shown = 0;
	struct signal g;

	while (1) {
		uint32_t want = 0;
		int m = status_mode, phase, req = apply_req;

		alive(ALIVE_LED);
		apply_req = 0;
		now = os_ticks_to_msec(os_ticks_get());
		if (req)
			t0 = now;
		phase = (now / 500) & 1;
		os_mutex_get(&sig_mutex, OS_WAIT_FOREVER);
		if (sig.ms && now - sig.from >= sig.ms)
			sig.ms = 0;
		g = sig;
		os_mutex_put(&sig_mutex);
		if (m == 4) {		/* button while switching on: white */
			want = (now / 150) & 1 ? 0x505050 : 0;
		} else if (m == 5) {	/* long enough, let go: green */
			want = 0x006000;
		} else if (warn_on) {
			want = shine(red, 0, 2, 255, now);
		} else if (g.ms) {
			want = shine(g.rgb, g.rainbow, g.fx, g.bri,
				     now - g.from);
		} else if (led_state.on) {
			uint8_t c[3] = { led_state.r, led_state.g, led_state.b };

			want = shine(c, led_state.rainbow, led_state.fx,
				     led_state.bri *
				     night_percent(cfg.night_led) / 100,
				     now - t0);
		} else if (wake_level) {
			/* below */
		} else if (m == 1) {	/* boot / connecting: dim blue */
			want = 40;
		} else if (m == 2 && phase) {	/* setup, chip busy: yellow */
			want = 120 << 16 | 80 << 8;
		} else if (m == 7) {	/* initial version: connected, dim green */
			want = 24 << 8;
		} else if (m == 3 && phase) {	/* error: blink red */
			want = 150 << 16;
		} else if (m == 6 && now % 3000 < 60) {	/* short setup */
			want = 60 << 16 | 40 << 8;
		}
		if (wake_level && m < 4 && !warn_on && !g.ms)
			want = sunrise(want, wake_level);
		if (paused)
			want = 0;
		if (want)
			lit_at = now | 1;
		else if (lit_at && now - lit_at > 2000)
			lit_at = 0;
		if (want != shown || req)
			led_set_rgb(want >> 16, want >> 8, want);
		shown = want;
		/* write to the flash once the light has settled, so a reboot
		 * brings it back instead of full brightness */
		if (save_at && (int)(now - save_at) > 1500) {
			save_at = 0;
			led_save();
		}
		os_thread_sleep(os_msec_to_ticks(20));
	}
}

void led_status(int mode)
{
	status_mode = mode;
}

void led_init(void)
{
	if (os_mutex_create(&led_mutex, "led", OS_MUTEX_INHERIT) != WM_SUCCESS ||
	    os_mutex_create(&sig_mutex, "signal", OS_MUTEX_INHERIT) != WM_SUCCESS)
		return;
	PMU_PowerOnVDDIO(0);
	gpt_drv_init(GPT3_ID);
	gpt = gpt_drv_open(GPT3_ID);
	if (!gpt) {
		wmprintf("[led] gpt3 open failed\r\n");
		return;
	}
	GPIO_PinMuxFun(GPIO_19, GPIO19_GPT3_CH2);
	GPIO_PinMuxFun(GPIO_21, GPIO21_GPT3_CH4);
	GPIO_PinMuxFun(GPIO_20, GPIO20_GPT3_CH3);
	CLK_GPTInternalClkSrc(CLK_GPT_ID_3, (CLK_Src_Type)0);
	CLK_ModuleClkDivider(CLK_GPT3, 0);
	gpt_drv_set(gpt, 0x051eb851);	/* longest interval, in us */
#ifndef DGW_MINI	/* there the ring only shows the state */
	led_restore();
#endif
	led_set_rgb(0, 0, 0);
	os_thread_create(&led_thread, "led", led_main, NULL, &led_stack,
			 OS_PRIO_3);
}
