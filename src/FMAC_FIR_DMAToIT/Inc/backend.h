/* g474-fmac-filter-bench: what the command layer (cmd.c) needs from the hardware.
 * Implemented by backend_target.c on the NUCLEO and by test/hostsim/backend_host.c on the PC.
 * All functions run in main-loop context. Return 0 on success, negative on error. */
#ifndef BACKEND_H
#define BACKEND_H

#include <stdint.h>

#define BE_OK           0
#define BE_ERR_ARG     (-1)
#define BE_ERR_HW      (-2)
#define BE_ERR_TIMEOUT (-3)
#define BE_ERR_UNSUP   (-4)

typedef struct
{
  uint32_t fs_hz;
  uint32_t fclk_hz;
  uint32_t block;
  uint32_t max_capture;
  uint32_t max_taps;
  uint32_t max_tone;
  uint32_t max_bench;
  uint8_t  is_sim;          /* 1 on the host simulator */
} be_info_t;

typedef struct
{
  uint32_t blocks;          /* stream blocks processed since STAT reset */
  uint32_t deadline_miss;   /* blocks whose processing took longer than one block period */
  uint32_t cyc_max;         /* worst block, from DMA IRQ entry to exit (cycles) */
  uint32_t cyc_avg;
  uint32_t budget;          /* cycles available per block */
  uint32_t fmac_timeouts;   /* FMAC polling loop gave up (should stay 0) */
  uint32_t fmac_sr;         /* FMAC SR error bits seen (OVFL | UNFL | SAT), sticky until reset */
  uint32_t adc_ovr;         /* ADC overrun flag seen */
  uint32_t dac_udr;         /* DAC DMA underrun flag seen */
  uint8_t  dma_mode;        /* stream FMAC access: 0 = CPU polling, 1 = DMA in and out */
} be_stats_t;

typedef struct
{
  uint32_t n;
  uint32_t taps;
  uint32_t fmac_cyc;        /* FMAC, CPU writes inputs and reads outputs (polling) */
  uint32_t model_cyc;       /* fir_model.c on the CPU (bit-exact model) */
  uint32_t cmsis_cyc;       /* CMSIS-DSP arm_fir_q15 on the CPU */
  int32_t  model_maxdiff;   /* max |FMAC - model|, must be 0 */
  int32_t  cmsis_maxdiff;   /* max |FMAC - CMSIS| (different rounding; small, not 0) */
} be_bench_t;

void     be_get_info(be_info_t *info);
int      be_set_filter(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip);
void     be_get_filter(const int16_t **h, uint16_t *p, uint8_t *r, uint8_t *clip);
/* IIR direct form 1 (b: p taps, a: q taps, a[0] multiplies y[n-1]); replaces the filter. */
int      be_set_iir(const int16_t *b, uint16_t p, const int16_t *a, uint16_t q, uint8_t r, uint8_t clip);
/* Feedback taps of the current filter; *q = 0 when it is a FIR. */
void     be_get_iir(const int16_t **a, uint16_t *q);
/* DAC sine: code[n] = mid + round(amp * sin(2*pi*k*n/len)), n = 0..len-1, repeated. */
int      be_tone(uint32_t k, uint32_t len, uint32_t amp, uint32_t mid);
int      be_dc(uint32_t code);
/* Two scratch buffers of max_capture samples each. CAP writes x to 0 and y to 1. XFER reads
 * its input from 0 and writes the output to 1. */
int16_t *be_buf(unsigned which);
/* Capture n consecutive stream samples (FMAC input x, FMAC output y) after skipping
 * skip_blocks blocks. *miss = deadline misses during the capture. Blocks until done. */
int      be_capture(uint32_t n, uint32_t skip_blocks, uint32_t *miss);
/* Pause the stream, filter buf0[0..n) from zero state into buf1, restart the stream. */
int      be_xfer(uint32_t n);
int      be_bench(uint32_t n, be_bench_t *res);
/* Stream FMAC access: 0 = CPU polling in the ADC DMA interrupt, 1 = FMAC input and output by DMA.
 * In DMA mode STAT cyc_avg/cyc_max count the ADC DMA ISR plus the two FMAC DMA ISRs. XFER and
 * BENCH always use the CPU path. The simulator accepts both and behaves the same. */
int      be_set_mode(uint8_t dma);
uint8_t  be_get_mode(void);
typedef struct
{
  uint32_t cyc_total;       /* whole run, DWT cycles (target only; 0 in the simulator) */
  uint32_t cyc_filter;      /* part spent in the FIR filtering (FMAC or C model) */
  int16_t  w[32];           /* final weights */
  uint16_t taps;
} be_lms_t;
/* Block LMS (lms.h) on buf0 = x and buf1 = d (n samples, multiple of 32); the error e replaces d in
 * buf1. use_fmac = 1: the FIR filtering runs on the FMAC; 0: on the CPU (C model). Pauses the stream. */
int      be_lms(uint32_t n, uint16_t taps, uint8_t shift, uint8_t use_fmac, be_lms_t *res);
/* Live analog output of the filtered stream on DAC1 CH2 (PA5 = LED2), one code per input sample,
 * delayed by two blocks (1.28 ms). Takes effect on the next stream start. be_out_code() = the code the
 * DAC is currently converting (DOR2 on the board; the last filtered sample in the simulator). */
int      be_set_out(uint8_t on);
uint8_t  be_get_out(void);
uint32_t be_out_code(void);
void     be_get_stats(be_stats_t *st);
void     be_reset_stats(void);

#endif /* BACKEND_H */
