#pragma once
#include "wmtypes.h"
#include <stdint.h>
enum { UART0_ID, UART1_ID }; enum { UART_8BIT };
int uart_drv_init(int id, int mode);
mdev_t *uart_drv_open(int id, uint32_t baud);
int uart_drv_close(mdev_t *d);
uint32_t uart_drv_read(mdev_t *d, uint8_t *b, uint32_t n);
uint32_t uart_drv_write(mdev_t *d, const uint8_t *b, uint32_t n);
