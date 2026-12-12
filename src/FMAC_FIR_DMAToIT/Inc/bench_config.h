/* g474-fmac-filter-bench: build-time configuration shared by the firmware and the host
 * simulator (test/hostsim). Portable: no HAL includes here. */
#ifndef BENCH_CONFIG_H
#define BENCH_CONFIG_H

#define BENCH_PROTO_VERSION   1U

/* Sample clock: TIM2 runs from PCLK1 = 170 MHz (APB1 prescaler 1, see SystemClock_Config),
 * so 170 MHz / 50 kHz = 3400 counts per sample, an exact integer. */
#define BENCH_TIM_CLK_HZ      170000000UL
#define BENCH_FS_HZ           50000UL
#define BENCH_TIM_PERIOD      (BENCH_TIM_CLK_HZ / BENCH_FS_HZ)          /* 3400 counts */
#if (BENCH_TIM_CLK_HZ % BENCH_FS_HZ) != 0
#error "fs must divide the timer clock exactly"
#endif

#define BENCH_BLOCK           32U     /* samples per ADC DMA half-buffer = per FMAC block */
#define BENCH_MAX_CAPTURE     4096U   /* samples per CAP/XFER */
#define BENCH_MAX_TONE        4096U   /* DAC table length */
#define BENCH_MAX_TAPS        64U     /* FMAC memory: 2*P + 32 words <= 256 */
#define BENCH_MAX_IIR_P       32U     /* IIR: FMAC memory (P+Q) + (P+16) + (Q+16) <= 256 */
#define BENCH_MAX_IIR_Q       32U
#define BENCH_MAX_BENCH_N     1024U   /* samples per BENCH run */

#define BENCH_DAC_MAX_CODE    4095U
#define BENCH_ADC_MID_CODE    2048

/* Cycle budget for one block at fs: 32 samples * 3400 cycles = 108800 cycles (0.64 ms). */
#define BENCH_BLOCK_BUDGET_CYC (BENCH_BLOCK * BENCH_TIM_PERIOD)

#endif /* BENCH_CONFIG_H */
