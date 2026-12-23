#pragma once
#include <stdint.h>
#include "mdev_uart.h"
typedef int GPT_ChannelNumber_Type; typedef int CLK_Src_Type; enum { GPT_CH_2 = 2, GPT_CH_3, GPT_CH_4, GPT3_ID = 3, CLK_GPT_ID_3 = 3, CLK_GPT3 = 15 };
int gpt_drv_init(int i); mdev_t *gpt_drv_open(int i); int gpt_drv_set(mdev_t *d, uint32_t v); int gpt_drv_pwm(mdev_t *d, int ch, uint32_t on, uint32_t off);
void gpt_drv_start(mdev_t *d); void gpt_drv_stop(mdev_t *d); void CLK_GPTInternalClkSrc(int i, int s); void CLK_ModuleClkDivider(int m, int d);
