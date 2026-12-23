/* util.c ohne den Neustart, den stellt sim_ha.c nach */
#define reboot_later unused_reboot_later
#define rebooting unused_rebooting
#define dev_id unused_dev_id
#define dev_ip unused_dev_ip
#include "../../app/src/util.c"
void pm_reboot_soc(void) {}

/* Einstellungen: "Modul.Name=Wert" je Zeile in der Datei $DGW_PSM, sonst nur im Speicher */
#include <time.h>
#include "../../app/src/cfg.c"
static struct { char k[40], v[140]; } psm[48];
static void psm_file(int write)
{
	const char *n = getenv("DGW_PSM");
	FILE *f = n ? fopen(n, write ? "w" : "r") : NULL;
	static char l[200];
	char *p;
	int i = 0;

	if (!f)
		return;
	if (write)
		for (; i < 48 && psm[i].k[0]; i++)
			fprintf(f, "%s=%s\n", psm[i].k, psm[i].v);
	else
		for (; i < 48 && fgets(l, sizeof(l), f); i++) {
			l[strcspn(l, "\n")] = 0;
			if (!(p = strchr(l, '=')))
				break;
			*p = 0;
			strncpy(psm[i].k, l, 39), strncpy(psm[i].v, p + 1, 139);
		}
	fclose(f);
}
int psm_get_single(const char *m, const char *n, char *o, unsigned l)
{
	static int loaded;
	char k[40];

	if (!loaded++)
		psm_file(0);
	snprintf(k, sizeof(k), "%s.%s", m, n);
	for (int i = 0; i < 48; i++)
		if (!strcmp(psm[i].k, k))
			return snprintf(o, l, "%s", psm[i].v), 0;
	return -1;
}
int psm_set_single(const char *m, const char *n, const char *v)
{
	char k[40];

	snprintf(k, sizeof(k), "%s.%s", m, n);
	for (int i = 0; i < 48; i++)
		if (!psm[i].k[0] || !strcmp(psm[i].k, k)) {
			strcpy(psm[i].k, k), snprintf(psm[i].v, 140, "%s", v);
			psm_file(1);
			return 0;
		}
	return -1;
}
unsigned int os_get_timestamp(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned int)(t.tv_sec * 1000000ULL + t.tv_nsec / 1000);
}
/* fuer alive.c */
#include <flash.h>
int wdt_drv_init(void) { return 0; } mdev_t *wdt_drv_open(const char *n) { return 0; } int wdt_drv_set_timeout(mdev_t *d, uint32_t t) { return 0; } int wdt_drv_start(mdev_t *d) { return 0; } int wdt_drv_strobe(mdev_t *d) { return 0; }
unsigned long long xTaskGetTotalTickCount(void) { return host_ms(); } void wlan_check_ip(void) {}
int wlan_get_current_rssi(short *r)
{
	*r = -61;
	return 0;
}
int is_uap_started(void) { return 0; }
