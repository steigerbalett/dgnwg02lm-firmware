#pragma once
#include <mdev_uart.h>
enum { ADC0_ID }; enum { ADC_CH0 }; enum { ADC_GAIN_0P5, ADC_GAIN_1, ADC_GAIN_2 }; typedef enum { adcResolution, adcVrefSource, adcGainSel, adcClockDivider } adc_cfg_param;
int adc_drv_init(int id); void adc_modify_default_config(adc_cfg_param p, int v);
mdev_t *adc_drv_open(int id, int ch); int adc_drv_close(mdev_t *d); int adc_drv_result(mdev_t *d);
