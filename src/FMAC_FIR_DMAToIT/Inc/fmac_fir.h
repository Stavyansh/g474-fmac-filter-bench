/* g474-fmac-filter-bench: FMAC FIR in polling mode, one block at a time (target only). */
#ifndef FMAC_FIR_H
#define FMAC_FIR_H

#include <stdint.h>

/* Load taps (b[0] multiplies x[n]), configure the FMAC, preload P-1 zeros and start it.
 * After this every input sample gives exactly one output sample. Main-loop context only
 * (uses HAL calls with tick timeouts). Returns 0 or -1. */
int  fmac_fir_configure(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip);
/* As fmac_fir_configure, but the P-1 preloaded history samples are hist (oldest first) instead of
 * zeros, so a block can continue a stream after the coefficients were replaced (block LMS). */
int  fmac_fir_configure_hist(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip, const int16_t *hist);
/* IIR direct form 1: B has p taps (b[0] multiplies x[n]), A has q taps (a[0] multiplies y[n-1]).
 * p, q in 1..BENCH_MAX_IIR_P/Q. Same one-output-per-input behaviour as the FIR. Returns 0 or -1. */
int  fmac_fir_configure_iir(const int16_t *b, uint16_t p, const int16_t *a, uint16_t q, uint8_t r, uint8_t clip);
/* Restart with the current taps and zero state. */
int  fmac_fir_restart(void);
/* Filter n samples. Safe in interrupt context (register access only). Returns 0, or -1 if
 * the FMAC stopped producing outputs (polling guard expired). */
int  fmac_fir_run(const int16_t *x, int16_t *y, uint32_t n);
/* Current FMAC->SR error bits (OVFL | UNFL | SAT). Interrupt-safe. */
uint32_t fmac_fir_read_errors(void);

/* IIR feedback taps in use; *q = 0 when the filter is a FIR. */
void fmac_fir_get_iir(const int16_t **a, uint16_t *q);
/* DMA access for the stream (FMAC input by DMA1 Ch2, output by DMA1 Ch5). The mode takes effect at
 * the next fmac_fir_restart(). XFER and BENCH always use the CPU (polling) path. */
int  fmac_fir_set_dma(uint8_t on);
uint8_t fmac_fir_is_dma(void);
/* DMA mode only. Arm the output DMA for n samples, and start the input DMA for n samples. Both
 * need the pointed-to buffers and the *size* variables to stay valid until the callbacks fire
 * (the HAL keeps the pointers). Return 0, or -1 if the HAL refuses (previous block unfinished). */
/* Called from DMA1_Channel5_IRQHandler (backend_target.c). */
void fmac_fir_dma_irq(void);
/* Output buffer handed to HAL_FMAC_FilterStart() by every restart in DMA mode. */
void fmac_fir_dma_first_output(int16_t *y, uint16_t *n);
int  fmac_fir_dma_arm_output(int16_t *y, uint16_t *n);
int  fmac_fir_dma_push_input(int16_t *x, uint16_t *n);

void fmac_fir_get(const int16_t **h, uint16_t *p, uint8_t *r, uint8_t *clip);

#endif /* FMAC_FIR_H */
