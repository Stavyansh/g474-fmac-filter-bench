/* g474-fmac-filter-bench: portable C model of the FMAC FIR datapath.
 *
 * Per output:  acc = sum_k ((int32)b[k] * x[n-k]) >> 8      (each q2.30 product truncated to q2.22)
 *              acc wrapped to 26 bits                          (RM0440 accumulator width; assumption)
 *              y   = (acc << r) >> 7, then saturated (clip) or wrapped to 16 bits.
 * The shift of 8 is the only value that reproduces all of ST's FMAC reference vectors exactly
 * (see test/fmac_model.py). ">>" on negative values is an arithmetic shift with GCC (floor),
 * which is what the fitted model uses. */
#include "fir_model.h"

#include <string.h>

#define PRODUCT_SHIFT 8
#define OUT_SHIFT     7
#ifndef FIR_MODEL_ACC_BITS
#define FIR_MODEL_ACC_BITS 26   /* override only for mutation tests of the bench */
#endif
#define ACC_BITS      FIR_MODEL_ACC_BITS

int fir_model_init(fir_model_t *m, const int16_t *h, uint16_t p, uint8_t r, uint8_t clip)
{
  if ((p < 2U) || (p > BENCH_MAX_TAPS) || (r > 7U))
  {
    return -1;
  }
  memcpy(m->h, h, (size_t)p * sizeof(int16_t));
  m->q = 0U;
  m->p = p;
  m->r = r;
  m->clip = (clip != 0U) ? 1U : 0U;
  fir_model_reset(m);
  return 0;
}

int iir_model_init(fir_model_t *m, const int16_t *b, uint16_t p, const int16_t *a, uint16_t q,
                   uint8_t r, uint8_t clip)
{
  if ((p < 1U) || (p > BENCH_MAX_IIR_P) || (q < 1U) || (q > BENCH_MAX_IIR_Q) || (r > 7U))
  {
    return -1;
  }
  memcpy(m->h, b, (size_t)p * sizeof(int16_t));
  memcpy(m->a, a, (size_t)q * sizeof(int16_t));
  m->p = p;
  m->q = q;
  m->r = r;
  m->clip = (clip != 0U) ? 1U : 0U;
  fir_model_reset(m);
  return 0;
}

void fir_model_reset(fir_model_t *m)
{
  memset(m->line, 0, sizeof(m->line));
  memset(m->yline, 0, sizeof(m->yline));
  m->pos = 0U;
  m->ypos = 0U;
}

static int32_t wrap_bits(int64_t v, unsigned bits)
{
  const uint64_t mask = (1ULL << bits) - 1ULL;
  const uint64_t half = 1ULL << (bits - 1U);
  uint64_t u = ((uint64_t)v + half) & mask;
  return (int32_t)((int64_t)u - (int64_t)half);
}

void fir_model_run(fir_model_t *m, const int16_t *x, int16_t *y, uint32_t n)
{
  const uint16_t p = m->p;
  for (uint32_t i = 0U; i < n; i++)
  {
    m->pos = (uint16_t)((m->pos + 1U) % p);
    m->line[m->pos] = x[i];

    int32_t acc = 0;              /* |sum| <= 64 * 2^22 = 2^28: no int32 overflow */
    uint16_t idx = m->pos;        /* x[n-k] */
    for (uint16_t k = 0U; k < p; k++)
    {
      acc += ((int32_t)m->h[k] * (int32_t)m->line[idx]) >> PRODUCT_SHIFT;
      idx = (idx == 0U) ? (uint16_t)(p - 1U) : (uint16_t)(idx - 1U);
    }

    if (m->q != 0U)
    {
      uint16_t yi = m->ypos;     /* y[n-1] */
      for (uint16_t k = 0U; k < m->q; k++)
      {
        acc += ((int32_t)m->a[k] * (int32_t)m->yline[yi]) >> PRODUCT_SHIFT;
        yi = (yi == 0U) ? (uint16_t)(m->q - 1U) : (uint16_t)(yi - 1U);
      }
    }

    int64_t v = (int64_t)wrap_bits(acc, ACC_BITS);
    v = (v * (int64_t)(1L << m->r)) >> OUT_SHIFT;
    if (m->clip != 0U)
    {
      if (v > 32767)  { v = 32767; }
      if (v < -32768) { v = -32768; }
      y[i] = (int16_t)v;
    }
    else
    {
      y[i] = (int16_t)wrap_bits(v, 16U);
    }
    if (m->q != 0U)
    {
      m->ypos = (uint16_t)((m->ypos + 1U) % m->q);
      m->yline[m->ypos] = y[i];
    }
  }
}
