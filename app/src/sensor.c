/* Light sensor (ADC0 channel 0 on GPIO42) and the button (GPIO5).
 * Raw value = average at gain 2 * 1200 / 32767 ("illumination").
 */
#include <mdev_adc.h>
#include <mdev_pinmux.h>
#include <string.h>
#include "dgw.h"

volatile int lux_value = -1, lux_smooth = -1;
volatile int lux_adc[2];	/* the last averages at gain 0.5 and 2 */
static mdev_t *adc;

static os_thread_t sens_thread;
static os_thread_stack_define(sens_stack, 2048);

/* Opens the ADC with this gain. Only the thread that has opened it may close it,
 * and that is the one of the sensor. */
int lux_gain(int gain)
{
	int i;

	if (adc)
		adc_drv_close(adc);
	adc_modify_default_config(adcGainSel, gain);
	adc = adc_drv_open(ADC0_ID, ADC_CH0);
	for (i = 0; i < 8 && adc; i++)
		adc_drv_result(adc);	/* the first ones after the change */
	return adc ? 0 : -1;
}

/* One value. 32767 are 2.4 V at gain 0.5, 1.2 V at 1 and 0.6 V at 2. The ADC goes
 * on above that, up to 35300 have been seen. In the dark it can be a little
 * below 0, which arrives as 65535 and less. */
int lux_sample(void)
{
	int v = adc_drv_result(adc) & 0xffff;

	rnd_add(v);		/* the lowest bits are noise */
	return v < 0xf000 ? v : v - 0x10000;
}

static int average(int gain)
{
	int i, sum = 0;

	if (lux_gain(gain) < 0)
		return 0;
	for (i = 0; i < 10; i++)
		sum += lux_sample();
	return sum / 10;
}

int read_lux(void)
{
	int v = average(ADC_GAIN_0P5);

	lux_adc[0] = v;
	v *= 4;
	/* the fine range as far as it goes, it is the better one in the dark */
	if (adc && v < 30000)
		lux_adc[1] = v = average(ADC_GAIN_2);
	if (!adc)
		return -1;
	return v < 0 ? 0 : v * 1200 / 32767;
}

/* The sensor is about linear, so one pair of values is enough. */
int lux_cal(int raw)
{
	if (raw < 0 || cfg.lux_raw <= 0 || cfg.lux_ref <= 0)
		return raw;
	return ((uint32_t)raw * cfg.lux_ref + cfg.lux_raw / 2) / cfg.lux_raw;
}

int button_level(void)
{
	return GPIO_ReadPinLevel(GPIO_5) == GPIO_IO_HIGH;
}

static void clear_wifi_and_reboot(void)
{
	wmprintf("[dgw] button held 10 s: WLAN-Daten loeschen, Setup-Modus\r\n");
	psm_set_single("network", "configured", "0");
	psm_set_single("dgw", "setup_tmp", "0");	/* it stays */
	psm_set_single("dgw", "web_pass", "");	/* forgotten password */
	restart_note(WHY_SETUP);
	reboot_later(500);
}

static void sens_main(os_thread_arg_t arg)
{
	int idle = button_idle();
	/* down since the start: it is stuck, or held to get the other bank. It
	 * counts only once it was up, or it would delete the WLAN after 10 s. */
	int pressed = button_level() != idle, presses = 0;
	uint32_t t_down = 0, t_up = 0, now, t_lux = 0;
	int long_sent = pressed, ema = -1, reset_done = pressed;

	while (1) {
		alive(ALIVE_SENSOR);
		host_step();
		now = os_ticks_to_msec(os_ticks_get());
		int level = button_level(), p = (level != idle);

		button_learn(level, now);

		if (p && !pressed) {
			pressed = 1;
			t_down = now;
			long_sent = button_ends();	/* it was for that */
		} else if (p && pressed) {
			if (!long_sent && now - t_down >= 1500) {
				button_event("long");
				long_sent = 1;
				presses = 0;
			}
			if (now - t_down >= 10000 && !reset_done) {
				reset_done = 1;
				led_set_rgb(255, 120, 0);
				clear_wifi_and_reboot();
			}
		} else if (!p && pressed) {
			pressed = reset_done = 0;
			t_up = now;
			if (!long_sent && now - t_down >= 30)
				presses++;
		}
		if (!pressed && presses && now - t_up > 400) {
			button_press(presses);
			presses = 0;
		}

		if (luxtest_wanted())
			luxtest_run();
		if (now - t_lux >= 1000) {
			int v = read_lux();
			t_lux = now;
			if (v >= 0) {
				ema = (ema < 0) ? v : (ema * 3 + v) / 4;
				lux_smooth = ema;
				lux_value = lux_cal(ema);
			}
			guard_step(now);
		}
		os_thread_sleep(os_msec_to_ticks(20));
	}
}

void button_init(void)
{
	GPIO_PinMuxFun(GPIO_5, GPIO5_GPIO5);
	GPIO_SetPinDir(GPIO_5, GPIO_INPUT);
}

void sensor_start(void)
{
	/* GPIO47 is connected on the board, purpose unknown: input, no pull */
	GPIO_PinMuxFun(GPIO_47, GPIO47_GPIO47);
	GPIO_SetPinDir(GPIO_47, GPIO_INPUT);
	GPIO_PinModeConfig(GPIO_47, PINMODE_NOPULL);

	if (adc_drv_init(ADC0_ID) != WM_SUCCESS)
		wmprintf("[sens] kein ADC\r\n");
	os_thread_create(&sens_thread, "sensor", sens_main, NULL, &sens_stack,
			 OS_PRIO_2);
}
