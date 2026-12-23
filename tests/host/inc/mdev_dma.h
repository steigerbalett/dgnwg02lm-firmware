#pragma once
#include <stdint.h>
#include "wmtypes.h"
typedef struct { uint32_t srcDmaAddr, destDmaAddr; int transfType, burstLength, srcAddrInc, destAddrInc, transfWidth; uint32_t transfLength; } DMA_CFG_Type;
typedef struct { DMA_CFG_Type dma_cfg; int perDmaInter; } dma_config_t;
enum { DMA_MEM_TO_PER = 1, DMA_ITEM_8 = 2, DMA_ADDR_NOCHANGE = 0, DMA_ADDR_INC = 1, DMA_TRANSF_WIDTH_32 = 3, DMA_PER13_SSP1_TX = 13 };
int dma_drv_init(void); mdev_t *dma_drv_open(void); int dma_drv_close(mdev_t *d);
int dma_drv_transfer(mdev_t *d, dma_config_t *c); int dma_drv_wait_for_transfer_complete(mdev_t *d, uint32_t t);
/* clock functions, only used by audio.c */
typedef struct { uint32_t refDiv, fbDiv, icp, postDivPattern, postDivModulo; int enaDither; uint32_t fract; int vcoClk_X2; } CLK_AupllConfig_Type;
typedef int CLK_Src_Type; enum { CLK_RC32M = 1, CLK_REFCLK_AUD = 7, SET = 1 }; int CLK_GetClkStatus(int c); void CLK_RC32MEnable(void); enum { DISABLE, ENABLE, CLK_SSP1 = 6, CLK_DMA = 36, CLK_AUPLL = 5, CLK_SSP_ID_1 = 1 };
void CLK_AupllDisable(void); void CLK_AupllEnable(CLK_AupllConfig_Type *c); void CLK_RefClkEnable(int s); void CLK_AupllRefClkSrc(int s);
void CLK_ModuleClkEnable(int m); void CLK_SSPClkSrc(int i, int s);
