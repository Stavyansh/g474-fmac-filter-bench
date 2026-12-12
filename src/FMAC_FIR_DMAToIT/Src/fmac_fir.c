/* g474-fmac-filter-bench: FMAC FIR driver, polling mode.
 *
 * Memory map inside the FMAC (256 words): coefficients [0, P + Q), X1 input buffer
 * [P + Q, 2P + Q + D1), Y output buffer [2P + Q + D1, 2P + 2Q + D1 + D2). A FIR has Q = 0, so
 * P <= 64 gives at most 160 words; the IIR limits (bench_config.h) are much smaller.
 *
 * Data path: the CPU writes input samples to WDATA and reads results from RDATA, checking
 * X1FULL / YEMPTY before every access, the same way ST's HAL does it (stm32g4xx_hal_fmac.c,
 * FMAC_WriteDataIncrementPtr / FMAC_ReadDataIncrementPtr). In addition, at most
 * FMAC_MAX_INFLIGHT samples are written ahead of the outputs read, which is smaller than
 * both D1 and D2, so neither buffer can overflow even if a flag were read one access late. */
#include "fmac_fir.h"

#include <string.h>

#include "main.h"
#include "bench_config.h"

extern FMAC_HandleTypeDef hfmac;
static DMA_HandleTypeDef hdma_fmac_read;   /* DMA1 Ch5: FMAC RDATA -> memory (not in the CubeMX MSP) */
static uint8_t s_dma;
static int16_t *s_first_y;
static uint16_t *s_first_n;
static uint8_t s_dma_ready;                /* read channel initialised */

#define FMAC_D1            16U   /* X1 space beyond the P samples the filter needs */
#define FMAC_D2            16U   /* Y buffer size */
#define FMAC_MAX_INFLIGHT  8U
#define FMAC_GUARD_SPINS   20000U  /* about 120 us at 170 MHz; one output takes < 1 us at P = 64 */

static int16_t  s_taps[BENCH_MAX_TAPS];
static int16_t  s_zeros[BENCH_MAX_TAPS];
static int16_t  s_a[BENCH_MAX_IIR_Q];
static uint16_t s_q;               /* 0 = FIR, otherwise IIR with q feedback taps */
static const int16_t *s_hist;       /* preload history for the next restart (NULL = zeros) */
static uint16_t s_p;
static uint8_t  s_r;
static uint8_t  s_clip;

int fmac_fir_configure(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip)
{
  if ((p < 2U) || (p > BENCH_MAX_TAPS) || (r > 7U))
  {
    return -1;
  }
  memcpy(s_taps, h, (size_t)p * sizeof(int16_t));
  s_p = p;
  s_q = 0U;
  s_r = r;
  s_clip = (clip != 0U) ? 1U : 0U;
  return fmac_fir_restart();
}

int fmac_fir_configure_hist(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip, const int16_t *hist)
{
  s_hist = hist;
  int rc = fmac_fir_configure(h, p, r, clip);
  s_hist = NULL;
  return rc;
}

int fmac_fir_configure_iir(const int16_t *b, uint16_t p, const int16_t *a, uint16_t q, uint8_t r, uint8_t clip)
{
  if ((p < 1U) || (p > BENCH_MAX_IIR_P) || (q < 1U) || (q > BENCH_MAX_IIR_Q) || (r > 7U))
  {
    return -1;
  }
  memcpy(s_taps, b, (size_t)p * sizeof(int16_t));
  memcpy(s_a, a, (size_t)q * sizeof(int16_t));
  s_p = p;
  s_q = q;
  s_r = r;
  s_clip = (clip != 0U) ? 1U : 0U;
  return fmac_fir_restart();
}

int fmac_fir_restart(void)
{
  FMAC_FilterConfigTypeDef cfg = {0};

  if (s_p == 0U)
  {
    return -1;
  }
  /* Stop whatever runs (also resets the FMAC's internal pointers). Not an error if idle. */
  (void)HAL_FMAC_FilterStop(&hfmac);

  cfg.CoeffBaseAddress  = 0U;
  cfg.CoeffBufferSize   = (uint8_t)(s_p + s_q);                 /* X2 holds B, then A */
  cfg.InputBaseAddress  = (uint8_t)(s_p + s_q);
  cfg.InputBufferSize   = (uint8_t)(s_p + FMAC_D1);
  cfg.InputThreshold    = FMAC_THRESHOLD_1;
  cfg.OutputBaseAddress = (uint8_t)(2U * s_p + s_q + FMAC_D1);
  cfg.OutputBufferSize  = (uint8_t)(s_q + FMAC_D2);             /* Q past outputs stay in Y */
  cfg.OutputThreshold   = FMAC_THRESHOLD_1;
  cfg.pCoeffA           = (s_q != 0U) ? s_a : NULL;
  cfg.CoeffASize        = (uint8_t)s_q;
  cfg.pCoeffB           = s_taps;
  cfg.CoeffBSize        = (uint8_t)s_p;
  cfg.Filter            = (s_q != 0U) ? FMAC_FUNC_IIR_DIRECT_FORM_1 : FMAC_FUNC_CONVO_FIR;
  cfg.InputAccess       = (s_dma != 0U) ? FMAC_BUFFER_ACCESS_DMA : FMAC_BUFFER_ACCESS_POLLING;
  cfg.OutputAccess      = (s_dma != 0U) ? FMAC_BUFFER_ACCESS_DMA : FMAC_BUFFER_ACCESS_POLLING;
  cfg.Clip              = (s_clip != 0U) ? FMAC_CLIP_ENABLED : FMAC_CLIP_DISABLED;
  cfg.P                 = (uint8_t)s_p;
  cfg.Q                 = (uint8_t)s_q;
  cfg.R                 = s_r;

  if (HAL_FMAC_FilterConfig(&hfmac, &cfg) != HAL_OK)
  {
    return -1;
  }
  /* P-1 zeros of input history (and Q zeros of output history for an IIR): the first new
   * sample then produces the first output. HAL treats a zero InputSize as "skip", which
   * matters for p = 1. */
  if (HAL_FMAC_FilterPreload(&hfmac, (s_hist != NULL) ? (int16_t *)s_hist : s_zeros, (uint8_t)(s_p - 1U),
                             (s_q != 0U) ? s_zeros : NULL, (uint8_t)s_q) != HAL_OK)
  {
    return -1;
  }
  if (HAL_FMAC_FilterStart(&hfmac, (s_dma != 0U) ? s_first_y : NULL, (s_dma != 0U) ? s_first_n : NULL) != HAL_OK)
  {
    return -1;
  }

  return 0;
}

int fmac_fir_set_dma(uint8_t on)
{
  if ((on != 0U) && (s_dma_ready == 0U))
  {
    /* Same configuration as ST's CubeMX output for the FMAC read request; the write channel
     * (DMA1 Ch2) comes from HAL_FMAC_MspInit. */
    __HAL_RCC_DMAMUX1_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    hdma_fmac_read.Instance                 = DMA1_Channel5;
    hdma_fmac_read.Init.Request             = DMA_REQUEST_FMAC_READ;
    hdma_fmac_read.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_fmac_read.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_fmac_read.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_fmac_read.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;
    hdma_fmac_read.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_fmac_read.Init.Mode                = DMA_NORMAL;
    hdma_fmac_read.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&hdma_fmac_read) != HAL_OK)
    {
      return -1;
    }
    __HAL_LINKDMA(&hfmac, hdmaOut, hdma_fmac_read);
    /* Same preemption level as the ADC DMA interrupt (1), so the three never nest and the
     * ISR cycle counts add up without double counting. */
    HAL_NVIC_SetPriority(DMA1_Channel5_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel5_IRQn);
    HAL_NVIC_SetPriority(DMA1_Channel2_IRQn, 1, 0);
    s_dma_ready = 1U;
  }
  s_dma = (on != 0U) ? 1U : 0U;
  return 0;
}

uint8_t fmac_fir_is_dma(void)
{
  return s_dma;
}

void fmac_fir_dma_irq(void)
{
  HAL_DMA_IRQHandler(&hdma_fmac_read);
}

void fmac_fir_dma_first_output(int16_t *y, uint16_t *n)
{
  s_first_y = y;
  s_first_n = n;
}

int fmac_fir_dma_arm_output(int16_t *y, uint16_t *n)
{
  return (HAL_FMAC_ConfigFilterOutputBuffer(&hfmac, y, n) == HAL_OK) ? 0 : -1;
}

int fmac_fir_dma_push_input(int16_t *x, uint16_t *n)
{
  return (HAL_FMAC_AppendFilterData(&hfmac, x, n) == HAL_OK) ? 0 : -1;
}

int fmac_fir_run(const int16_t *x, int16_t *y, uint32_t n)
{
  FMAC_TypeDef *f = hfmac.Instance;
  uint32_t w = 0U, rd = 0U, spins = 0U;

  while (rd < n)
  {
    if ((w < n) && ((w - rd) < FMAC_MAX_INFLIGHT) && ((f->SR & FMAC_SR_X1FULL) == 0U))
    {
      f->WDATA = (uint32_t)(uint16_t)x[w];
      w++;
    }
    if ((f->SR & FMAC_SR_YEMPTY) == 0U)
    {
      y[rd] = (int16_t)(uint16_t)(f->RDATA & FMAC_RDATA_RDATA);
      rd++;
      spins = 0U;
    }
    else if (++spins > FMAC_GUARD_SPINS)
    {
      return -1;
    }
  }
  return 0;
}

uint32_t fmac_fir_read_errors(void)
{
  /* Only reads the current OVFL / UNFL / SAT bits. This code does not depend on how the
   * hardware clears them; the caller ORs them into a sticky value that STATRESET clears. */
  return hfmac.Instance->SR & (FMAC_SR_OVFL | FMAC_SR_UNFL | FMAC_SR_SAT);
}

void fmac_fir_get_iir(const int16_t **a, uint16_t *q)
{
  *a = s_a;
  *q = s_q;
}

void fmac_fir_get(const int16_t **h, uint16_t *p, uint8_t *r, uint8_t *clip)
{
  *h = s_taps;
  *p = s_p;
  *r = s_r;
  *clip = s_clip;
}
