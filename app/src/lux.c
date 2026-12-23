/* From the raw value of the light sensor (sensor.c) to lux. */
#include "dgw.h"

/* Raw value and 1/10 lx, PROVISIONAL: five values of one gateway (2026-12-23), daylight
 * up to 5 lx and LED lamps above. Daylight counts more than an LED of the same
 * brightness and reaches the end of the range before 200 lx. The last pair goes on
 * like the one before, there the sensor sees no difference any more. */
static const uint16_t curve[][2] = { { 31, 0 }, { 421, 50 }, { 3427, 1630 },
				     { 4124, 3000 }, { LUX_TOP, 5000 } };

static uint32_t curve_at(int raw)
{
	int i = 1;

	raw = cfg_int(raw, curve[0][0], LUX_TOP);
	while (raw > curve[i][0])
		i++;
	return curve[i - 1][1] + (raw - curve[i - 1][0]) *
	       (curve[i][1] - curve[i - 1][1]) /
	       (curve[i][0] - curve[i - 1][0]);
}

/* raw value to lux. A pair of values from a lux meter moves the curve. */
int lux_cal(int raw)
{
	uint32_t v, ref = curve_at(cfg.lux_raw);

	if (raw < 0)
		return raw;
	v = curve_at(raw);
	if (cfg.lux_ref > 0 && ref)
		v = (uint64_t)v * cfg.lux_ref * 10 / ref;
	return (v + 5) / 10;
}
