/* g474-fmac-filter-bench host simulator: backend.h without hardware.
 *
 * SIMULATION ONLY. The FMAC is replaced by fir_model.c, and the DAC -> jumper -> ADC loop by
 * a simple analog model with gain and offset errors, a static non-linearity and Gaussian
 * noise. Its parameters are arbitrary test stimuli chosen to exercise the analysis code in
 * test/run_tests.py. They are NOT datasheet figures and say nothing about the real board.
 * Used to test the protocol, the firmware command code (cmd.c, compiled unchanged) and the
 * Python bench end to end. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "backend_host.h"
#include "bench_config.h"
#include "filter_taps.h"
#include "fir_model.h"
#include "lms.h"

static sim_params_t s_par;
static fir_model_t  s_stream;               /* the "FMAC" in the running stream */
static fir_model_t  s_xfer;
static int16_t      s_taps[BENCH_MAX_TAPS];
static int16_t      s_a[BENCH_MAX_IIR_Q];
static uint16_t     s_p, s_q;
static uint8_t      s_r, s_clip;
static uint16_t     s_tone[BENCH_MAX_TONE];
static uint32_t     s_tone_len;             /* 0 = DC */
static uint32_t     s_dc;
static uint64_t     s_t;                    /* sample counter */
static int16_t      s_buf[2][BENCH_MAX_CAPTURE];
static uint32_t     s_blocks;
static uint8_t      s_out_on;
static uint32_t     s_out_code = 2048U;     /* code of the last filtered sample while OUT is ON */
static uint8_t      s_mode_dma;             /* accepted and reported; the simulated FMAC behaves the same */
static uint64_t     s_rng = 0x9E3779B97F4A7C15ULL;

static double rng_uniform(void)
{
  /* xorshift64* */
  s_rng ^= s_rng >> 12;
  s_rng ^= s_rng << 25;
  s_rng ^= s_rng >> 27;
  return (double)((s_rng * 2685821657736338717ULL) >> 11) * (1.0 / 9007199254740992.0);
}

static double rng_gauss(void)
{
  double u1 = rng_uniform(), u2 = rng_uniform();
  if (u1 < 1e-300)
  {
    u1 = 1e-300;
  }
  return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

void sim_init(const sim_params_t *p)
{
  s_par = *p;
  s_rng ^= p->seed * 0xD1B54A32D192ED03ULL;
  const filter_def_t *f = &g_filters[FILTER_DEFAULT_INDEX];
  (void)be_set_filter(f->taps, f->num_taps, f->r, 1U);
  (void)be_dc(2048U);
}

/* DAC code -> ADC code through the simulated loop. */
static uint16_t analog_loop(uint32_t dac_code)
{
  double v = (double)dac_code * (1.0 + s_par.dac_gain_err) + s_par.dac_offset_lsb;   /* DAC, in LSB */
  double u = (v - 2048.0) / 2048.0;
  v += s_par.hd2_lsb * u * u + s_par.hd3_lsb * u * u * u;                           /* static non-linearity */
  v = v * (1.0 + s_par.adc_gain_err) + s_par.adc_offset_lsb + s_par.noise_lsb * rng_gauss();
  long c = lround(v);
  if (c < 0)    { c = 0; }
  if (c > 4095) { c = 4095; }
  return (uint16_t)c;
}

static int16_t next_x(void)
{
  uint32_t code = (s_tone_len != 0U) ? s_tone[s_t % s_tone_len] : s_dc;
  s_t++;
  return (int16_t)(((int32_t)analog_loop(code) - BENCH_ADC_MID_CODE) * 16);
}

/* ------------------------------------------------------------------ backend.h */
void be_get_info(be_info_t *info)
{
  info->fs_hz = BENCH_FS_HZ;
  info->fclk_hz = BENCH_TIM_CLK_HZ;
  info->block = BENCH_BLOCK;
  info->max_capture = BENCH_MAX_CAPTURE;
  info->max_taps = BENCH_MAX_TAPS;
  info->max_tone = BENCH_MAX_TONE;
  info->max_bench = BENCH_MAX_BENCH_N;
  info->is_sim = 1U;
}

int be_set_filter(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip)
{
  if (fir_model_init(&s_stream, h, p, r, clip) != 0)
  {
    return BE_ERR_ARG;
  }
  memcpy(s_taps, h, (size_t)p * sizeof(int16_t));
  s_p = p;
  s_q = 0U;
  s_r = r;
  s_clip = clip ? 1U : 0U;
  return BE_OK;
}

int be_set_iir(const int16_t *b, uint16_t p, const int16_t *a, uint16_t q, uint8_t r, uint8_t clip)
{
  if (iir_model_init(&s_stream, b, p, a, q, r, clip) != 0)
  {
    return BE_ERR_ARG;
  }
  memcpy(s_taps, b, (size_t)p * sizeof(int16_t));
  memcpy(s_a, a, (size_t)q * sizeof(int16_t));
  s_p = p;
  s_q = q;
  s_r = r;
  s_clip = clip ? 1U : 0U;
  return BE_OK;
}

void be_get_iir(const int16_t **a, uint16_t *q)
{
  *a = s_a;
  *q = s_q;
}

void be_get_filter(const int16_t **h, uint16_t *p, uint8_t *r, uint8_t *clip)
{
  *h = s_taps;
  *p = s_p;
  *r = s_r;
  *clip = s_clip;
}

int be_tone(uint32_t k, uint32_t len, uint32_t amp, uint32_t mid)
{
  if ((len < 2U) || (len > BENCH_MAX_TONE) || (k >= len) || (amp > mid) || (mid + amp > BENCH_DAC_MAX_CODE))
  {
    return BE_ERR_ARG;
  }
  for (uint32_t n = 0U; n < len; n++)
  {
    /* same float arithmetic as the target (backend_target.c) */
    float ph = 6.28318530718f * (float)((k * n) % len) / (float)len;
    float v = (float)mid + (float)amp * sinf(ph);
    s_tone[n] = (uint16_t)floorf(v + 0.5f);
  }
  s_tone_len = len;
  s_t = 0U;
  return BE_OK;
}

int be_dc(uint32_t code)
{
  if (code > BENCH_DAC_MAX_CODE)
  {
    return BE_ERR_ARG;
  }
  s_dc = code;
  s_tone_len = 0U;
  return BE_OK;
}

int16_t *be_buf(unsigned which)
{
  return s_buf[which ? 1U : 0U];
}

int be_capture(uint32_t n, uint32_t skip_blocks, uint32_t *miss)
{
  int16_t x, y;
  if ((n == 0U) || (n > BENCH_MAX_CAPTURE))
  {
    return BE_ERR_ARG;
  }
  for (uint32_t i = 0U; i < skip_blocks * BENCH_BLOCK; i++)
  {
    x = next_x();
    fir_model_run(&s_stream, &x, &y, 1U);
  }
  for (uint32_t i = 0U; i < n; i++)
  {
    x = next_x();
    fir_model_run(&s_stream, &x, &y, 1U);
    s_buf[0][i] = x;
    s_buf[1][i] = y;
    if (s_out_on)
    {
      long c = ((long)y >> 4) + BENCH_ADC_MID_CODE;   /* same conversion as the target */
      s_out_code = (uint32_t)((c < 0) ? 0 : ((c > (long)BENCH_DAC_MAX_CODE) ? (long)BENCH_DAC_MAX_CODE : c));
    }
  }
  /* the stream runs in whole blocks: finish the last one */
  for (uint32_t i = n % BENCH_BLOCK; (i != 0U) && (i < BENCH_BLOCK); i++)
  {
    x = next_x();
    fir_model_run(&s_stream, &x, &y, 1U);
  }
  s_blocks += skip_blocks + (n + BENCH_BLOCK - 1U) / BENCH_BLOCK;
  *miss = 0U;
  return BE_OK;
}

int be_xfer(uint32_t n)
{
  int mrc = (s_q != 0U) ? iir_model_init(&s_xfer, s_taps, s_p, s_a, s_q, s_r, s_clip)
                        : fir_model_init(&s_xfer, s_taps, s_p, s_r, s_clip);
  if ((n == 0U) || (n > BENCH_MAX_CAPTURE) || (mrc != 0))
  {
    return BE_ERR_ARG;
  }
  fir_model_run(&s_xfer, s_buf[0], s_buf[1], n);
  fir_model_reset(&s_stream);           /* the target restarts the FMAC after XFER */
  return BE_OK;
}

int be_lms(uint32_t n, uint16_t taps, uint8_t shift, uint8_t use_fmac, be_lms_t *res)
{
  lms_t l;
  (void)use_fmac;                       /* the simulated FMAC is the C model either way */
  if ((n == 0U) || (n > BENCH_MAX_CAPTURE) || ((n % LMS_BLOCK) != 0U) || (lms_init(&l, taps, shift) != 0))
  {
    return BE_ERR_ARG;
  }
  if (lms_run(&l, s_buf[0], s_buf[1], s_buf[1], n, lms_filter_model, NULL) != 0)
  {
    return BE_ERR_HW;
  }
  memset(res, 0, sizeof(*res));
  memcpy(res->w, l.w, sizeof(l.w));
  res->taps = taps;
  fir_model_reset(&s_stream);
  return BE_OK;
}

int be_bench(uint32_t n, be_bench_t *res)
{
  (void)n;
  (void)res;
  return BE_ERR_UNSUP;                  /* cycle counts exist only on the target */
}

int be_set_out(uint8_t on)
{
  s_out_on = on ? 1U : 0U;
  return BE_OK;
}

uint8_t be_get_out(void)
{
  return s_out_on;
}

uint32_t be_out_code(void)
{
  return s_out_code;
}

int be_set_mode(uint8_t dma)
{
  s_mode_dma = dma ? 1U : 0U;
  fir_model_reset(&s_stream);           /* the target restarts the FMAC on a mode change */
  return BE_OK;
}

uint8_t be_get_mode(void)
{
  return s_mode_dma;
}

void be_get_stats(be_stats_t *st)
{
  memset(st, 0, sizeof(*st));
  st->blocks = s_blocks;
  st->budget = BENCH_BLOCK_BUDGET_CYC;
  st->dma_mode = s_mode_dma;
}

void be_reset_stats(void)
{
  s_blocks = 0U;
}
