/* g474-fmac-filter-bench: portable C model of the FMAC FIR datapath, bit-exact with
 * test/fmac_model.py (which was fitted to ST's FMAC reference vectors).
 * Also covers the IIR direct form 1 mode. Runs on the target (BENCH cross-check against the real FMAC) and on the host simulator. */
#ifndef FIR_MODEL_H
#define FIR_MODEL_H

#include <stdint.h>
#include "bench_config.h"

typedef struct
{
  int16_t  h[BENCH_MAX_TAPS];      /* b[0] multiplies x[n] */
  int16_t  line[BENCH_MAX_TAPS];   /* delay line, circular */
  uint16_t p;
  uint16_t pos;                    /* index of the newest sample in line[] */
  uint8_t  r;
  uint8_t  clip;
  /* IIR (direct form 1) part; q = 0 means plain FIR. a[0] multiplies y[n-1]. */
  int16_t  a[BENCH_MAX_IIR_Q];
  int16_t  yline[BENCH_MAX_IIR_Q]; /* past outputs, circular */
  uint16_t q;
  uint16_t ypos;                   /* index of the newest output in yline[] */
} fir_model_t;

/* Returns 0, or -1 if p is outside 2..BENCH_MAX_TAPS or r > 7. State starts at zero. */
int  fir_model_init(fir_model_t *m, const int16_t *h, uint16_t p, uint8_t r, uint8_t clip);
/* IIR: y[n] = 2^r (sum b[k] x[n-k] + sum a[k] y[n-1-k]), same truncation per product. The
 * 16-bit output after clip or wrap is what feeds back. p, q in 1..BENCH_MAX_IIR_P/Q. */
int  iir_model_init(fir_model_t *m, const int16_t *b, uint16_t p, const int16_t *a, uint16_t q,
                    uint8_t r, uint8_t clip);
void fir_model_reset(fir_model_t *m);
void fir_model_run(fir_model_t *m, const int16_t *x, int16_t *y, uint32_t n);

#endif /* FIR_MODEL_H */
