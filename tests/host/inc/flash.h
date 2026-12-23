#pragma once
#include <stdint.h>
#include "wmtypes.h"
typedef struct { uint8_t fl_dev; uint32_t fl_start; uint32_t fl_size; } flash_desc_t;
mdev_t *flash_drv_open(int dev);
int flash_drv_close(mdev_t *d);
int flash_drv_erase(mdev_t *d, unsigned long start, unsigned long size);
int flash_drv_write(mdev_t *d, const uint8_t *b, uint32_t n, uint32_t addr);
int flash_drv_read(mdev_t *d, uint8_t *b, uint32_t n, uint32_t addr);
