/* What the SDK leaves to the board: start of FreeRTOS, crashes, settings (PSM),
 * place of the WLAN firmware */
#include <string.h>
#include <stdio.h>
#include <wmstdio.h>
#include <wm_os.h>
#include <flash.h>
#include <partition.h>
#include <psm-v2.h>
#include <lowlevel_drivers.h>
#include <timers.h>
#include <mw300_wdt.h>
#include "netz.h"

int main(void);
void heap_start(void);
void arch_reboot(void);
os_mutex_t biglock;

/* ---- start ---- */

static void feed(TimerHandle_t t)
{
	WDT_RestartCounter();
}

static void main_thread(void *arg)
{
	log_add("[dgw] FreeRTOS laeuft\n");
	log_start();
	if (os_mutex_create(&biglock, "big_lock", OS_MUTEX_INHERIT) == WM_SUCCESS) {
		netz_start();	/* the web server opens its socket before the WLAN is up */
		int setup = main();

		early_done();
		/* the setup WLAN stays open as long as it takes, alive.c does
		 * not look after it */
		if (setup)
			xTimerStart(xTimerCreate("wdt", pdMS_TO_TICKS(5000), pdTRUE, NULL, feed), 0);
	}
	vTaskDelete(NULL);
}

/* how many bits of the priority of an interrupt does the chip keep? */
static void log_priority(void)
{
	char s[] = "[dgw] Vorrang der Interrupts: 0 Bits\n";
	uint8_t old = NVIC->IP[0];

	NVIC->IP[0] = 0xff;
	s[30] += __builtin_popcount(NVIC->IP[0]);
	NVIC->IP[0] = old;
	log_add(s);
}

/* called by the start code of the SDK, replaces its weak one */
int os_init(void)
{
	early_clocks();
	log_priority();
	heap_start();
	/* The start code of the SDK leaves a priority bit to the sub-priority if
	 * the chip has four of them. FreeRTOS refuses to work in an interrupt
	 * then. */
	NVIC_SetPriorityGrouping(3);
	xTaskCreate(main_thread, "main", 1536, NULL, tskIDLE_PRIORITY + 3, NULL);
	vTaskStartScheduler();
	return -WM_FAIL;
}

/* ---- crashes: rescue.c notes the place and restarts ---- */

__attribute__((naked, section(".ram.fault"))) void HardFault_IRQHandler(void)
{
	__asm volatile("mrs r0, msp\n mrs r1, psp\n b HardFault_IRQHandler_C\n");
}

void dgw_assert(const char *file, int line)
{
	char d[12];
	int n = sizeof(d);

	/* no printf: this may be in an interrupt or with a full stack */
	d[--n] = 0;
	d[--n] = '\n';
	do
		d[--n] = '0' + line % 10;
	while (line /= 10);
	d[--n] = ':';
	log_add("\n[dgw] Fehler in ");
	log_add(file);
	log_add(d + n);
	__asm volatile("udf #0");	/* HardFault, so it stands in /diag */
	while (1)
		;
}

void vApplicationStackOverflowHook(TaskHandle_t t, char *name)
{
	log_add("\n[dgw] Stapel voll: ");
	log_add(name);
	log_add("\n");
	__asm volatile("udf #1");
}

/* libraries of the SDK */
void _wm_assert(const char *file, int line, const char *what)
{
	dgw_assert(file, line);
}

/* the SDK registers its own output of registers here, rescue.c is enough */
void HardFault_IRQHandler_C_ptr_register(void) { }

/* ---- console commands of the SDK: there is no command line ---- */
struct cli_command;
int cli_register_command(const struct cli_command *c) { return 0; }
int cli_unregister_command(const struct cli_command *c) { return 0; }

/* ---- time since the start, the SDK only wants to compare ---- */

unsigned long long xTaskGetTotalTickCount(void)
{
	TimeOut_t t;

	vTaskSetTimeOutState(&t);
	return ((unsigned long long)t.xOverflowCount << 32) | t.xTimeOnEntering;
}

uint32_t netz_random(void)
{
#ifndef DGW_MINI
	void rnd_bytes(void *out, int n);
	uint32_t v;

	rnd_bytes(&v, sizeof(v));
	return v;
#else
	/* start numbers of connections, the small firmware encrypts nothing */
	static uint32_t x;
	uint8_t mac[6] = { 0 };
	int wlan_get_mac_address(uint8_t *dest);

	if (!x) {
		wlan_get_mac_address(mac);
		x = 2463534242u ^ (mac[3] << 16 | mac[4] << 8 | mac[5]);
	}
	x ^= SysTick->VAL + (xTaskGetTickCount() << 13);
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return x ? x : 1;
#endif
}

/* ---- settings, names as in the original SDK of the device: module "." variable ---- */

static psm_hnd_t psm;

int app_psm_init(void)
{
	struct partition_entry *p;
	flash_desc_t f;
	int rc = part_init();

	if (rc != WM_SUCCESS)
		return rc;
	p = part_get_layout_by_name("psm", NULL);
	if (!p)
		return -WM_FAIL;
	part_to_flash_desc(p, &f);
	return psm_module_init(&f, &psm, NULL);
}

static int full_name(char *out, int size, const char *module, const char *var)
{
	return snprintf(out, size, "%s.%s", module, var) < size ? 0 : -1;
}

/* 0 or a negative number, like the one of the SDK before */
int psm_get_single(const char *module, const char *var, char *value, unsigned max)
{
	char name[48];
	int n;

	if (!max)
		return -WM_E_INVAL;
	value[0] = 0;
	if (!psm || full_name(name, sizeof(name), module, var))
		return -WM_FAIL;
	n = psm_get_variable(psm, name, value, max - 1);
	if (n < 0) {
		value[0] = 0;
		return n;
	}
	value[n] = 0;
	return WM_SUCCESS;
}

int psm_set_single(const char *module, const char *var, const char *value)
{
	char name[48];

	if (!psm || full_name(name, sizeof(name), module, var))
		return -WM_FAIL;
	return psm_set_variable(psm, name, value, strlen(value));
}

/* ---- firmware of the WLAN chip: it is a part of this image ---- */

extern const uint8_t wlan_fw[], wlan_fw_end[];	/* wlanfw.S */
#define XIP 0x1f000000u

int wlan_firmware(flash_desc_t *fl)
{
	struct partition_entry *p;
	uint8_t head[16];
	uint32_t off = (uint32_t)wlan_fw - XIP;
	short idx = 0;
	mdev_t *d = NULL;
	int i, rc;

	/* this image is in one of the two banks: look where the data is */
	for (i = 0; i < 2; i++) {
		p = part_get_layout_by_name("appfw", &idx);
		if (!p)
			break;
		part_to_flash_desc(p, fl);
		d = flash_drv_open(fl->fl_dev);
		rc = d ? flash_drv_read(d, head, sizeof(head), fl->fl_start + off) : -1;
		if (d)
			flash_drv_close(d);
		/* the version is in the checksum of the xz data right after */
		if (rc == WM_SUCCESS && !memcmp(head, wlan_fw, sizeof(head))) {
			fl->fl_start += off;
			fl->fl_size = wlan_fw_end - wlan_fw;
			return WM_SUCCESS;
		}
	}
	return -WM_FAIL;
}

const char *netz_hostname(void)
{
	void host_step(void);
	const char *host_name(void);

	host_step();
	return host_name();
}
