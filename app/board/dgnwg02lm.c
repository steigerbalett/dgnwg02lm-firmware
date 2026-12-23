/* Board support for the Xiaomi Gateway 2 (DGNWG02LM): what the SDK has to know
 * about the circuit around the 88MW300. The names are given by board.h of the
 * SDK, which calls these functions at the start.
 *
 *   GPIO2/3    UART0, console on the header (pins 8 and 4)
 *   GPIO5      button
 *   GPIO13/14  UART1 to the Zigbee chip JN5169
 *   GPIO19-21  LED ring, driven by led.c
 *   GPIO44/45  antenna switch, controlled by the WLAN part
 */
#include <wm_os.h>
#include <board.h>
#include <lowlevel_drivers.h>

#define BUTTON GPIO_5
#define NO_PIN (-1)

struct pin {
	int gpio, use;
};

static const struct pin uart_pins[][2] = {
	[UART0_ID] = { { GPIO_2, GPIO2_UART0_TXD }, { GPIO_3, GPIO3_UART0_RXD } },
	[UART1_ID] = { { GPIO_13, GPIO13_UART1_TXD }, { GPIO_14, GPIO14_UART1_RXD } },
};
static const struct pin antenna_pins[2] = {
	{ GPIO_44, PINMUX_FUNCTION_7 }, { GPIO_45, PINMUX_FUNCTION_7 },
};

#define FLAG int
void early_start(void);

static void connect_pair(const struct pin pair[2])
{
	const struct pin *p;

	for (p = pair; p < pair + 2; p++)
		GPIO_PinMuxFun(p->gpio, p->use);
}

/* ---- clocks: the board has no 32 kHz crystal and no 32 kHz oscillator, so
 * the RC oscillator of the chip takes over and has to be calibrated ---- */
int board_32k_xtal() { return 0; }
int board_32k_osc() { return 0; }
int board_rc32k_calib() { return 1; }
int board_cpu_freq() { return 200 * 1000 * 1000; }

/* ---- pins ---- */
void board_gpio_power_on()
{
	int wakeup;

	early_start();		/* first of all, it is the way back */
	connect_pair(antenna_pins);
	for (wakeup = 0; wakeup < 2; wakeup++)
		PMU_ConfigWakeupPin(wakeup, 0);
}

void board_uart_pin_config(int id)
{
	if (id == UART0_ID || id == UART1_ID)
		connect_pair(uart_pins[id]);
}

/* SSP1 is the speaker, audio.c connects it. I2C and USB are not used. */
void board_ssp_pin_config(int id, FLAG cs) { }
void board_i2c_pin_config(int id) { }
void board_usb_pin_config() { }

/* ---- buttons: sensor.c reads the only one ---- */
int board_button_pressed(int pin)
{
	if (pin == NO_PIN)
		return 0;
	GPIO_SetPinDir(pin, GPIO_INPUT);
	return !GPIO_ReadPinLevel(pin);
}

int board_button_1() { return BUTTON; }
int board_button_2() { return NO_PIN; }
int board_button_3() { return NO_PIN; }

/* ---- status LEDs of the SDK: there are none, it ignores pin -1 ---- */
static output_gpio_cfg_t no_led(void)
{
	return (output_gpio_cfg_t){ .gpio = NO_PIN };
}

output_gpio_cfg_t board_led_1() { return no_led(); }
output_gpio_cfg_t board_led_2() { return no_led(); }
output_gpio_cfg_t board_led_3() { return no_led(); }
output_gpio_cfg_t board_led_4() { return no_led(); }

/* light sensor: channel 0 on GPIO42. 2 and 3 are the antenna switch. */
int board_adc_pin_config(int adc, int channel)
{
	if (channel != ADC_CH0)
		return -WM_FAIL;
	GPIO_PinMuxFun(GPIO_42, PINMUX_FUNCTION_1);
	return WM_SUCCESS;
}

/* the switch is there, the first antenna is the one in use */
int board_antenna_switch_ctrl() { return 1; }
unsigned int board_antenna_select() { return 1; }

/* no limits of our own: those stored in the WLAN chip and by the access point */
struct pwr_table *board_region_pwr_tbl(board_country_code_t c) { return NULL; }
