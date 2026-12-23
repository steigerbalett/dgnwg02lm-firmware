#pragma once
enum { GPIO_0, GPIO_1, GPIO_5 = 5, GPIO_19 = 19, GPIO_20, GPIO_21, GPIO_35 = 35, GPIO_36, GPIO_38 = 38, GPIO_39, GPIO_47 = 47 }; enum { GPIO0_GPIO0, GPIO1_GPIO1, GPIO5_GPIO5 = 0, GPIO47_GPIO47 = 0, GPIO35_SSP1_CLK = 3, GPIO36_SSP1_FRM = 3, GPIO38_SSP1_TXD = 3, GPIO39_SSP1_RXD = 3, GPIO39_GPIO39 = 0, GPIO19_GPT3_CH2 = 1, GPIO20_GPT3_CH3 = 1, GPIO21_GPT3_CH4 = 1 };
enum { PINMODE_DEFAULT, PINMODE_PULLUP, PINMODE_PULLDOWN, PINMODE_NOPULL }; void GPIO_PinModeConfig(int pin, int m);
enum { GPIO_INPUT, GPIO_OUTPUT }; enum { GPIO_IO_LOW, GPIO_IO_HIGH };
void GPIO_PinMuxFun(int pin, int f); void GPIO_SetPinDir(int pin, int d); void GPIO_WritePinOutput(int pin, int l);
int GPIO_ReadPinLevel(int pin);
