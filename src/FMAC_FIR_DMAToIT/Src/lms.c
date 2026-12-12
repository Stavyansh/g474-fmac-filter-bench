/* g474-fmac-filter-bench: block LMS, see lms.h for the exact arithmetic. */
#include "lms.h"

#include <string.h>

#include "fir_model.h"

int lms_init(lms_t *l, uint16_t taps, uint8_t shift)
{
  if ((taps < 2U) || (taps > LMS_MAX_TAPS) || (shift < LMS_MIN_SHIFT) || (shift > LMS_MAX_SHIFT))
  {
    return -1;
  }
  memset(l, 0, sizeof(*l));
  l->taps = taps;
  l->shift = shift;
  return 0;
}

static int16_t sat16(int64_t v)
{
  if (v > 32767)  { return 32767; }
  if (v < -32768) { return -32768; }
  return (int16_t)v;
}

int lms_filter_model(void *ctx, const int16_t *w, uint16_t taps, const int16_t *hist,
                     const int16_t *x, int16_t *y, uint32_t n)
{
  static fir_model_t m;
  int16_t scratch[LMS_MAX_TAPS];
  (void)ctx;
  if (fir_model_init(&m, w, taps, 0U, 1U) != 0)
  {
    return -1;
  }
  fir_model_run(&m, hist, scratch, (uint32_t)(taps - 1U));    /* load the history, drop the outputs */
  fir_model_run(&m, x, y, n);
  return 0;
}

int lms_run(lms_t *l, const int16_t *x, const int16_t *d, int16_t *e, uint32_t n,
            lms_filter_fn filter, void *ctx)
{
  const uint16_t taps = l->taps;
  const int64_t half = (int64_t)1 << (l->shift - 1U);
  int16_t hist[LMS_MAX_TAPS];
  int16_t y[LMS_BLOCK];
  int16_t eb[LMS_BLOCK];

  if ((n == 0U) || ((n % LMS_BLOCK) != 0U))
  {
    return -1;
  }
  for (uint32_t j = 0U; j < n; j += LMS_BLOCK)
  {
    const int16_t *xb = &x[j];
    for (uint16_t m = 0U; m < (uint16_t)(taps - 1U); m++)        /* x[j - (taps-1) + m], zero before x[0] */
    {
      int64_t idx = (int64_t)j - (int64_t)(taps - 1U) + (int64_t)m;
      hist[m] = (idx >= 0) ? x[idx] : (int16_t)0;
    }
    int rc = filter(ctx, l->w, taps, hist, xb, y, LMS_BLOCK);
    if (rc != 0)
    {
      return rc;
    }
    for (uint32_t i = 0U; i < LMS_BLOCK; i++)
    {
      eb[i] = sat16((int64_t)d[j + i] - (int64_t)y[i]);
    }
    for (uint16_t k = 0U; k < taps; k++)
    {
      int64_t g = 0;
      for (uint32_t i = 0U; i < LMS_BLOCK; i++)
      {
        int64_t ii = (int64_t)i - (int64_t)k;                    /* x[i - k] */
        int32_t xv = (ii >= 0) ? xb[ii] : hist[(int64_t)(taps - 1U) + ii];
        g += (int64_t)eb[i] * (int64_t)xv;
      }
      l->w[k] = sat16((int64_t)l->w[k] + ((g + half) >> l->shift));
    }
    memcpy(&e[j], eb, sizeof(eb));
  }
  return 0;
}
