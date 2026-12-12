/* g474-fmac-filter-bench: block LMS adaptive FIR filter, portable C (target and host simulator).
 *
 * The FMAC has no adaptation hardware, so the work is split: the FMAC (or the C model) does the
 * FIR filtering with the current weights, and the CPU does the error, the gradient and the
 * weight update, then loads the new weights into the FMAC before the next block.
 *
 * Per block of LMS_BLOCK samples (all integer, reproduced bit for bit by test/fmac_model.py lms()):
 *   y[i] = FIR(w, x)[i]                 FMAC arithmetic (r = 0, clip on), history = previous taps-1 inputs
 *   e[i] = sat16(d[i] - y[i])
 *   g[k] = sum_i e[i] * x[i-k]          int64, k = 0..taps-1, x[] continues across blocks
 *   w[k] = sat16(w[k] + ((g[k] + 2^(shift-1)) >> shift))      arithmetic shift, floor
 * The weights used for a block are those from before that block's update. */
#ifndef LMS_H
#define LMS_H

#include <stdint.h>

#define LMS_BLOCK      32U
#define LMS_MAX_TAPS   32U
#define LMS_MIN_SHIFT  8U
#define LMS_MAX_SHIFT  40U

/* Filter LMS_BLOCK samples x[0..n) with weights w (taps, w[0] multiplies x[n]); hist holds the
 * taps-1 inputs before x[0], oldest first. Writes n outputs. Returns 0 or negative on failure. */
typedef int (*lms_filter_fn)(void *ctx, const int16_t *w, uint16_t taps, const int16_t *hist,
                             const int16_t *x, int16_t *y, uint32_t n);

typedef struct
{
  int16_t  w[LMS_MAX_TAPS];
  uint16_t taps;
  uint8_t  shift;
} lms_t;

/* taps 2..LMS_MAX_TAPS, shift LMS_MIN_SHIFT..LMS_MAX_SHIFT. Weights start at zero. */
int lms_init(lms_t *l, uint16_t taps, uint8_t shift);
/* n must be a multiple of LMS_BLOCK. d and e may be the same array (d[i] is read before e[i] is
 * written, within the block). Returns 0, or the first failing filter call's code. */
int lms_run(lms_t *l, const int16_t *x, const int16_t *d, int16_t *e, uint32_t n,
            lms_filter_fn filter, void *ctx);
/* Ready-made filter: the bit-exact C model (fir_model.c). */
int lms_filter_model(void *ctx, const int16_t *w, uint16_t taps, const int16_t *hist,
                     const int16_t *x, int16_t *y, uint32_t n);

#endif /* LMS_H */
