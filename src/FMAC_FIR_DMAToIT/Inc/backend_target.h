/* g474-fmac-filter-bench: target-only entry points of backend_target.c. */
#ifndef BACKEND_TARGET_H
#define BACKEND_TARGET_H

#include "cmd.h"

/* Init TIM2, DAC2, ADC1 and their DMA, load the default filter, DAC at mid-scale, and start
 * the stream. Call after HAL_Init, SystemClock_Config, the FMAC init and the VCP init. */
int be_target_init(void);
const cmd_io_t *be_target_io(void);

/* Used by the FMAC callbacks in main.c. be_dma_stream_active() is 1 once the bench stream runs
 * in DMA mode (the stage-1 self-test finished long before, and never runs in DMA mode). */
int  be_dma_stream_active(void);
void be_dma_output_ready(void);
void be_dma_error(void);
void be_dma_isr_account(uint32_t cycles);

#endif /* BACKEND_TARGET_H */
