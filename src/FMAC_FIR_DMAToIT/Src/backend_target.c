/* g474-fmac-filter-bench: the NUCLEO-G474RE side of backend.h, plus the UART byte I/O.
 *
 * Signal path (all clocked by TIM2 at fs = 50 kHz):
 *
 *   TIM2 update (TRGO) ---> DAC2 CH1 takes the next table value (DMA1 Ch4, circular) -> PA6
 *   TIM2 CH2, PWM mode 2 --> ADC1 IN1 samples PA0 half a period later (10 us after the DAC
 *                            update, so the DAC output has settled)
 *   ADC1 -> DMA1 Ch3 (circular, 2 x 32 samples) -> half/full IRQ -> q15 -> FMAC -> y
 *
 * Wiring: one jumper from PA6 (Arduino D12, CN5) to PA0 (Arduino A0, CN8). Pins from ST's
 * NUCLEO-G474RE BSP/HAL sources (DAC2_OUT1 = PA6). DAC1 (PA4) is not used: see docs/PLAN.md;
 * and ADC_SingleConversion_TriggerSW_Init (PA0 = ADC1_IN1 = A0, CN7 pin 28).
 *
 * DMA1 Ch1 and Ch2 stay with ST's FMAC example (stage 1 self-test). Nothing here changes
 * the ST-generated init code; CubeMX regeneration from the .ioc would leave this file alone. */
#include <math.h>
#include <string.h>

#include "main.h"
#include "stm32g4xx_nucleo.h"
#include "arm_math.h"

#include "backend.h"
#include "backend_target.h"
#include "bench_config.h"
#include "cmd.h"
#include "filter_taps.h"
#include "fir_model.h"
#include "fmac_fir.h"
#include "lms.h"

/* ------------------------------------------------------------------ handles */
TIM_HandleTypeDef htim2;
DAC_HandleTypeDef hdac2;
DAC_HandleTypeDef hdac1;          /* DAC1 CH2 = PA5 = LED2: the filtered output (OUT ON) */
DMA_HandleTypeDef hdma_dac1_ch2;
ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;
DMA_HandleTypeDef hdma_dac2_ch1;

/* ------------------------------------------------------------------ buffers */
static uint16_t s_adc_ring[2U * BENCH_BLOCK];
static uint16_t s_tone[BENCH_MAX_TONE];
static int16_t  s_buf[2][BENCH_MAX_CAPTURE];
static int16_t  s_bench_in[BENCH_MAX_BENCH_N];
static int16_t  s_bench_fmac[BENCH_MAX_BENCH_N];
static int16_t  s_bench_ref[BENCH_MAX_BENCH_N];
static q15_t    s_cmsis_coeffs[BENCH_MAX_TAPS + 1U];
static q15_t    s_cmsis_state[BENCH_MAX_TAPS + 1U + BENCH_MAX_BENCH_N];
static fir_model_t s_model;

/* Live filtered output (OUT ON): 2 x 32 DAC1 CH2 codes, circular DMA paced by the same TIM2 update as
 * the ADC. Block k is written into half (k & 1) when it has been filtered; the DAC starts on half 0
 * from inside the first block, so it always plays the half that was finished one block earlier. */
static uint16_t s_out_ring[2U * BENCH_BLOCK];
static volatile uint8_t s_out_on;
static volatile uint8_t s_out_pending;      /* DAC DMA still to be started by the first block */

/* DMA mode: block k uses buffer pair [k & 1]. The HAL keeps pointers to these and to the size
 * variables until the transfers finish, so they are static. */
static int16_t  s_dma_x[2][BENCH_BLOCK];
static int16_t  s_dma_y[2][BENCH_BLOCK];
static uint16_t s_dma_in_n = BENCH_BLOCK;
static uint16_t s_dma_out_n = BENCH_BLOCK;
static volatile uint8_t s_push_idx, s_out_idx;
static volatile uint8_t s_dma_mode;

/* ------------------------------------------------------------------ stream state (ISR) */
static volatile uint8_t  s_streaming;
static volatile uint8_t  s_block_done;
static volatile uint8_t  s_cap_active;
static volatile uint32_t s_cap_n, s_cap_got, s_cap_skip, s_cap_miss;

static volatile uint32_t s_blocks, s_miss, s_cyc_max, s_fmac_to, s_fmac_sr;
static volatile uint64_t s_cyc_sum;

/* ------------------------------------------------------------------ helpers */
static void dwt_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* Copy one finished block into the capture buffers, if a capture is running. */
static void capture_block(const int16_t *xq, const int16_t *yq)
{
  if (s_cap_active != 0U)
  {
    if (s_cap_skip != 0U)
    {
      s_cap_skip--;
    }
    else
    {
      uint32_t got = s_cap_got;
      uint32_t take = s_cap_n - got;
      if (take > BENCH_BLOCK)
      {
        take = BENCH_BLOCK;
      }
      memcpy(&s_buf[0][got], xq, take * sizeof(int16_t));
      memcpy(&s_buf[1][got], yq, take * sizeof(int16_t));
      s_cap_got = got + take;
      if (s_cap_got >= s_cap_n)
      {
        s_cap_active = 0U;
      }
    }
  }
}

static void convert_block(const uint16_t *src, int16_t *xq)
{
  for (uint32_t i = 0U; i < BENCH_BLOCK; i++)
  {
    xq[i] = (int16_t)(((int32_t)src[i] - BENCH_ADC_MID_CODE) * 16);   /* 12-bit -> q1.15 */
  }
}

static void out_write(unsigned half, const int16_t *y)
{
  uint16_t *dst = &s_out_ring[half * BENCH_BLOCK];
  for (uint32_t i = 0U; i < BENCH_BLOCK; i++)
  {
    int32_t c = ((int32_t)y[i] >> 4) + BENCH_ADC_MID_CODE;   /* inverse of the input conversion */
    dst[i] = (uint16_t)((c < 0) ? 0 : ((c > (int32_t)BENCH_DAC_MAX_CODE) ? (int32_t)BENCH_DAC_MAX_CODE : c));
  }
  if (s_out_pending != 0U)
  {
    s_out_pending = 0U;
    (void)HAL_DAC_Start_DMA(&hdac1, DAC_CHANNEL_2, (uint32_t *)s_out_ring, 2U * BENCH_BLOCK, DAC_ALIGN_12B_R);
  }
}

static void process_block(const uint16_t *src)
{
  if (s_dma_mode != 0U)
  {
    /* DMA mode: hand the block to the FMAC input DMA and return. The result arrives in
     * be_dma_output_ready(). If the HAL still has the previous block, this one is lost. */
    int16_t *xq = s_dma_x[s_push_idx];
    convert_block(src, xq);
    s_dma_in_n = BENCH_BLOCK;
    if (fmac_fir_dma_push_input(xq, &s_dma_in_n) != 0)
    {
      s_fmac_to++;
      s_miss++;
      if (s_cap_active != 0U)
      {
        s_cap_miss++;
      }
    }
    else
    {
      s_push_idx ^= 1U;
    }
    return;
  }

  int16_t xq[BENCH_BLOCK];
  int16_t yq[BENCH_BLOCK];

  convert_block(src, xq);
  if (fmac_fir_run(xq, yq, BENCH_BLOCK) != 0)
  {
    s_fmac_to++;
  }
  s_fmac_sr |= fmac_fir_read_errors();
  if (s_out_on != 0U)
  {
    out_write((src == s_adc_ring) ? 0U : 1U, yq);
  }
  capture_block(xq, yq);
  s_block_done = 1U;
}

/* FMAC output DMA finished one block (called from HAL_FMAC_OutputDataReadyCallback in main.c). */
void be_dma_output_ready(void)
{
  uint8_t i = s_out_idx;
  if (s_out_on != 0U)
  {
    out_write(i, s_dma_y[i]);
  }
  capture_block(s_dma_x[i], s_dma_y[i]);
  s_fmac_sr |= fmac_fir_read_errors();
  s_blocks++;
  s_out_idx = i ^ 1U;
  if (s_streaming != 0U)
  {
    s_dma_out_n = BENCH_BLOCK;
    if (fmac_fir_dma_arm_output(s_dma_y[s_out_idx], &s_dma_out_n) != 0)
    {
      s_fmac_to++;
    }
  }
}

int be_dma_stream_active(void)
{
  return (int)s_dma_mode;
}

void be_dma_error(void)
{
  s_fmac_to++;
}

/* Adds the time of a DMA1 Ch2 / Ch5 interrupt (FMAC input and output) to the CPU-load total. */
void be_dma_isr_account(uint32_t cycles)
{
  s_cyc_sum += cycles;
  if (cycles > s_cyc_max)
  {
    s_cyc_max = cycles;
  }
}

void DMA1_Channel5_IRQHandler(void)
{
  uint32_t t0 = DWT->CYCCNT;
  fmac_fir_dma_irq();
  be_dma_isr_account(DWT->CYCCNT - t0);
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
  if ((hadc == &hadc1) && (s_streaming != 0U))
  {
    process_block(&s_adc_ring[0]);
  }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if ((hadc == &hadc1) && (s_streaming != 0U))
  {
    process_block(&s_adc_ring[BENCH_BLOCK]);
  }
}

/* Cycle count covers the whole IRQ: HAL dispatch, conversion, FMAC, capture copy. */
void DMA1_Channel3_IRQHandler(void)
{
  uint32_t t0 = DWT->CYCCNT;
  HAL_DMA_IRQHandler(&hdma_adc1);
  if (s_dma_mode != 0U)
  {
    /* Blocks are counted when the FMAC output DMA finishes; this ISR only converts and
     * starts the input DMA. Its time, and that of the two FMAC DMA ISRs, is the CPU load. */
    be_dma_isr_account(DWT->CYCCNT - t0);
    return;
  }
  if (s_block_done != 0U)
  {
    uint32_t dt = DWT->CYCCNT - t0;
    s_block_done = 0U;
    s_blocks++;
    s_cyc_sum += dt;
    if (dt > s_cyc_max)
    {
      s_cyc_max = dt;
    }
    if (dt > BENCH_BLOCK_BUDGET_CYC)
    {
      s_miss++;
      if (s_cap_active != 0U)
      {
        s_cap_miss++;
      }
    }
  }
}

void DMA1_Channel6_IRQHandler(void)
{
  HAL_DMA_IRQHandler(&hdma_dac1_ch2);
}

void DMA1_Channel4_IRQHandler(void)
{
  HAL_DMA_IRQHandler(&hdma_dac2_ch1);
}

/* ------------------------------------------------------------------ MSP (HAL weak overrides) */
void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM2)
  {
    __HAL_RCC_TIM2_CLK_ENABLE();
  }
}

void HAL_DAC_MspInit(DAC_HandleTypeDef *hdac)
{
  GPIO_InitTypeDef gpio = {0};

  if (hdac->Instance == DAC1)
  {
    __HAL_RCC_DAC1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin  = GPIO_PIN_5;                 /* PA5 = DAC1_OUT2 = LED2 */
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    hdma_dac1_ch2.Instance                 = DMA1_Channel6;
    hdma_dac1_ch2.Init.Request             = DMA_REQUEST_DAC1_CHANNEL2;
    hdma_dac1_ch2.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_dac1_ch2.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_dac1_ch2.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_dac1_ch2.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;
    hdma_dac1_ch2.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_dac1_ch2.Init.Mode                = DMA_CIRCULAR;
    hdma_dac1_ch2.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&hdma_dac1_ch2) != HAL_OK)
    {
      Error_Handler();
    }
    __HAL_LINKDMA(hdac, DMA_Handle2, hdma_dac1_ch2);
    HAL_NVIC_SetPriority(DMA1_Channel6_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel6_IRQn);
  }

  if (hdac->Instance == DAC2)
  {
    __HAL_RCC_DAC2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin  = GPIO_PIN_6;                 /* PA6 = DAC2_OUT1 = Arduino D12 */
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    hdma_dac2_ch1.Instance                 = DMA1_Channel4;
    hdma_dac2_ch1.Init.Request             = DMA_REQUEST_DAC2_CHANNEL1;
    hdma_dac2_ch1.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_dac2_ch1.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_dac2_ch1.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_dac2_ch1.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;      /* as ST's DAC example */
    hdma_dac2_ch1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_dac2_ch1.Init.Mode                = DMA_CIRCULAR;
    hdma_dac2_ch1.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&hdma_dac2_ch1) != HAL_OK)
    {
      Error_Handler();
    }
    __HAL_LINKDMA(hdac, DMA_Handle1, hdma_dac2_ch1);
    HAL_NVIC_SetPriority(DMA1_Channel4_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel4_IRQn);
  }
}

void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)
{
  GPIO_InitTypeDef gpio = {0};
  RCC_PeriphCLKInitTypeDef clk = {0};

  if (hadc->Instance == ADC1)
  {
    clk.PeriphClockSelection = RCC_PERIPHCLK_ADC12;      /* as ST's ADC examples */
    clk.Adc12ClockSelection  = RCC_ADC12CLKSOURCE_SYSCLK;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK)
    {
      Error_Handler();
    }
    __HAL_RCC_ADC12_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin  = GPIO_PIN_0;                 /* PA0 = ADC1_IN1 = Arduino A0 */
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    hdma_adc1.Instance                 = DMA1_Channel3;
    hdma_adc1.Init.Request             = DMA_REQUEST_ADC1;
    hdma_adc1.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_adc1.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_adc1.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_adc1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_adc1.Init.Mode                = DMA_CIRCULAR;
    hdma_adc1.Init.Priority            = DMA_PRIORITY_VERY_HIGH;
    if (HAL_DMA_Init(&hdma_adc1) != HAL_OK)
    {
      Error_Handler();
    }
    __HAL_LINKDMA(hadc, DMA_Handle, hdma_adc1);
    HAL_NVIC_SetPriority(DMA1_Channel3_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel3_IRQn);
  }
}

/* ------------------------------------------------------------------ peripheral init */
static int tim2_init(void)
{
  TIM_ClockConfigTypeDef  src = {0};
  TIM_MasterConfigTypeDef master = {0};
  TIM_OC_InitTypeDef      oc = {0};

  htim2.Instance               = TIM2;
  htim2.Init.Prescaler         = 0U;
  htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim2.Init.Period            = BENCH_TIM_PERIOD - 1U;         /* 3399: 50 kHz update */
  htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)                    { return -1; }
  src.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &src) != HAL_OK)      { return -1; }
  if (HAL_TIM_PWM_Init(&htim2) != HAL_OK)                     { return -1; }
  master.MasterOutputTrigger = TIM_TRGO_UPDATE;                /* DAC trigger */
  master.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &master) != HAL_OK) { return -1; }
  /* PWM mode 2: OC2REF goes high at CNT = CCR2, i.e. half a period after the update.
   * The ADC triggers on that rising edge. No GPIO is set to TIM2_CH2, so no pin toggles. */
  oc.OCMode     = TIM_OCMODE_PWM2;
  oc.Pulse      = BENCH_TIM_PERIOD / 2U;
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2) != HAL_OK) { return -1; }
  return 0;
}

static int dac1_init(void)
{
  DAC_ChannelConfTypeDef ch = {0};

  hdac1.Instance = DAC1;
  if (HAL_DAC_Init(&hdac1) != HAL_OK) { return -1; }
  ch.DAC_HighFrequency           = DAC_HIGH_FREQUENCY_INTERFACE_MODE_AUTOMATIC;
  ch.DAC_DMADoubleDataMode       = DISABLE;
  ch.DAC_SignedFormat            = DISABLE;
  ch.DAC_SampleAndHold           = DAC_SAMPLEANDHOLD_DISABLE;
  ch.DAC_Trigger                 = DAC_TRIGGER_T2_TRGO;
  ch.DAC_Trigger2                = DAC_TRIGGER_NONE;
  ch.DAC_OutputBuffer            = DAC_OUTPUTBUFFER_ENABLE;
  ch.DAC_ConnectOnChipPeripheral = DAC_CHIPCONNECT_EXTERNAL;
  ch.DAC_UserTrimming            = DAC_TRIMMING_FACTORY;
  if (HAL_DAC_ConfigChannel(&hdac1, &ch, DAC_CHANNEL_2) != HAL_OK) { return -1; }
  if (HAL_DACEx_SelfCalibrate(&hdac1, &ch, DAC_CHANNEL_2) != HAL_OK) { return -1; }
  return 0;
}

static int dac2_init(void)
{
  DAC_ChannelConfTypeDef ch = {0};

  hdac2.Instance = DAC2;
  if (HAL_DAC_Init(&hdac2) != HAL_OK) { return -1; }
  ch.DAC_HighFrequency           = DAC_HIGH_FREQUENCY_INTERFACE_MODE_AUTOMATIC;
  ch.DAC_DMADoubleDataMode       = DISABLE;
  ch.DAC_SignedFormat            = DISABLE;
  ch.DAC_SampleAndHold           = DAC_SAMPLEANDHOLD_DISABLE;
  ch.DAC_Trigger                 = DAC_TRIGGER_T2_TRGO;
  ch.DAC_Trigger2                = DAC_TRIGGER_NONE;
  ch.DAC_OutputBuffer            = DAC_OUTPUTBUFFER_ENABLE;
  ch.DAC_ConnectOnChipPeripheral = DAC_CHIPCONNECT_EXTERNAL;
  ch.DAC_UserTrimming            = DAC_TRIMMING_FACTORY;
  if (HAL_DAC_ConfigChannel(&hdac2, &ch, DAC_CHANNEL_1) != HAL_OK) { return -1; }
  if (HAL_DACEx_SelfCalibrate(&hdac2, &ch, DAC_CHANNEL_1) != HAL_OK) { return -1; }
  return 0;
}

static int adc1_init(void)
{
  ADC_MultiModeTypeDef   mm = {0};
  ADC_ChannelConfTypeDef ch = {0};

  hadc1.Instance                   = ADC1;
  hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;   /* 42.5 MHz, as ST's 170 MHz G474 examples */
  hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
  hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
  hadc1.Init.GainCompensation      = 0U;
  hadc1.Init.ScanConvMode          = ADC_SCAN_DISABLE;
  hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
  hadc1.Init.LowPowerAutoWait      = DISABLE;
  hadc1.Init.ContinuousConvMode    = DISABLE;
  hadc1.Init.NbrOfConversion       = 1U;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv      = ADC_EXTERNALTRIG_T2_CC2;
  hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_RISING;
  hadc1.Init.SamplingMode          = ADC_SAMPLING_MODE_NORMAL;
  hadc1.Init.DMAContinuousRequests = ENABLE;                     /* needed for circular DMA */
  hadc1.Init.Overrun               = ADC_OVR_DATA_OVERWRITTEN;
  hadc1.Init.OversamplingMode      = DISABLE;
  if (HAL_ADC_Init(&hadc1) != HAL_OK) { return -1; }
  mm.Mode = ADC_MODE_INDEPENDENT;
  if (HAL_ADCEx_MultiModeConfigChannel(&hadc1, &mm) != HAL_OK) { return -1; }
  ch.Channel      = ADC_CHANNEL_1;
  ch.Rank         = ADC_REGULAR_RANK_1;
  ch.SamplingTime = ADC_SAMPLETIME_47CYCLES_5;   /* 1.1 us at 42.5 MHz */
  ch.SingleDiff   = ADC_SINGLE_ENDED;
  ch.OffsetNumber = ADC_OFFSET_NONE;
  ch.Offset       = 0U;
  if (HAL_ADC_ConfigChannel(&hadc1, &ch) != HAL_OK) { return -1; }
  if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) { return -1; }
  return 0;
}

/* ------------------------------------------------------------------ stream control */
static void stream_stop(void)
{
  s_streaming = 0U;
  s_cap_active = 0U;
  (void)HAL_ADC_Stop_DMA(&hadc1);
  s_block_done = 0U;
  if (s_out_on != 0U)
  {
    (void)HAL_DAC_Stop_DMA(&hdac1, DAC_CHANNEL_2);   /* holds its last code */
    s_out_pending = 1U;                             /* the next stream restarts it on block 0 */
  }
}

static int stream_start(void)
{
  s_dma_mode = fmac_fir_is_dma();
  s_push_idx = 0U;
  s_out_idx = 0U;
  s_dma_out_n = BENCH_BLOCK;
  if (s_dma_mode != 0U)
  {
    fmac_fir_dma_first_output(s_dma_y[0], &s_dma_out_n);   /* FilterStart arms the output DMA */
  }
  if (fmac_fir_restart() != 0)
  {
    return BE_ERR_HW;
  }
  s_streaming = 1U;
  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)s_adc_ring, 2U * BENCH_BLOCK) != HAL_OK)
  {
    s_streaming = 0U;
    return BE_ERR_HW;
  }
  return BE_OK;
}

int be_target_init(void)
{
  dwt_init();
  if ((tim2_init() != 0) || (dac2_init() != 0) || (adc1_init() != 0))
  {
    return BE_ERR_HW;
  }
  if (be_dc(2048U) != BE_OK)
  {
    return BE_ERR_HW;
  }
  if (fmac_fir_configure(g_filters[FILTER_DEFAULT_INDEX].taps, g_filters[FILTER_DEFAULT_INDEX].num_taps,
                         g_filters[FILTER_DEFAULT_INDEX].r, 1U) != 0)
  {
    return BE_ERR_HW;
  }
  if (stream_start() != BE_OK)
  {
    return BE_ERR_HW;
  }
  if (HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2) != HAL_OK)    /* starts the counter too */
  {
    return BE_ERR_HW;
  }
  return BE_OK;
}

/* ------------------------------------------------------------------ backend.h */
void be_get_info(be_info_t *info)
{
  info->fs_hz       = HAL_RCC_GetPCLK1Freq() / BENCH_TIM_PERIOD;  /* from the real clock tree */
  info->fclk_hz     = HAL_RCC_GetHCLKFreq();
  info->block       = BENCH_BLOCK;
  info->max_capture = BENCH_MAX_CAPTURE;
  info->max_taps    = BENCH_MAX_TAPS;
  info->max_tone    = BENCH_MAX_TONE;
  info->max_bench   = BENCH_MAX_BENCH_N;
  info->is_sim      = 0U;
}

int be_set_filter(const int16_t *h, uint16_t p, uint8_t r, uint8_t clip)
{
  if ((p < 2U) || (p > BENCH_MAX_TAPS) || (r > 7U))
  {
    return BE_ERR_ARG;
  }
  stream_stop();
  if (fmac_fir_configure(h, p, r, clip) != 0)
  {
    return BE_ERR_HW;
  }
  return stream_start();
}

int be_set_iir(const int16_t *b, uint16_t p, const int16_t *a, uint16_t q, uint8_t r, uint8_t clip)
{
  if ((p < 1U) || (p > BENCH_MAX_IIR_P) || (q < 1U) || (q > BENCH_MAX_IIR_Q) || (r > 7U))
  {
    return BE_ERR_ARG;
  }
  stream_stop();
  if (fmac_fir_configure_iir(b, p, a, q, r, clip) != 0)
  {
    return BE_ERR_HW;
  }
  return stream_start();
}

void be_get_iir(const int16_t **a, uint16_t *q)
{
  fmac_fir_get_iir(a, q);
}

int be_set_mode(uint8_t dma)
{
  stream_stop();
  if (fmac_fir_set_dma(dma) != 0)
  {
    return BE_ERR_HW;
  }
  return stream_start();
}

uint8_t be_get_mode(void)
{
  return fmac_fir_is_dma();
}

/* OUT ON takes PA5 (LED2, so the heartbeat stops) and turns it into the DAC1 CH2 analog output. DAC1 is
 * initialised only now, so with OUT OFF the board behaves exactly as before. */
int be_set_out(uint8_t on)
{
  if ((on != 0U) == (s_out_on != 0U))
  {
    return BE_OK;
  }
  stream_stop();
  if (on != 0U)
  {
    memset(s_out_ring, 0, sizeof(s_out_ring));
    if (dac1_init() != 0)
    {
      return BE_ERR_HW;
    }
    s_out_on = 1U;
    s_out_pending = 1U;
  }
  else
  {
    s_out_on = 0U;
    s_out_pending = 0U;
    (void)HAL_DAC_Stop_DMA(&hdac1, DAC_CHANNEL_2);
    (void)HAL_DAC_DeInit(&hdac1);
    BSP_LED_Init(LED2);                      /* PA5 back to a GPIO output */
  }
  return stream_start();
}

uint8_t be_get_out(void)
{
  return s_out_on;
}

uint32_t be_out_code(void)
{
  return (uint32_t)(DAC1->DOR2 & 0xFFFU);
}

void be_get_filter(const int16_t **h, uint16_t *p, uint8_t *r, uint8_t *clip)
{
  fmac_fir_get(h, p, r, clip);
}

int be_tone(uint32_t k, uint32_t len, uint32_t amp, uint32_t mid)
{
  if ((len < 2U) || (len > BENCH_MAX_TONE) || (k >= len) || (amp > mid) ||
      ((mid + amp) > BENCH_DAC_MAX_CODE))
  {
    return BE_ERR_ARG;
  }
  (void)HAL_DAC_Stop_DMA(&hdac2, DAC_CHANNEL_1);
  for (uint32_t n = 0U; n < len; n++)
  {
    /* reduce k*n modulo len first so the float phase stays accurate */
    float ph = 6.28318530718f * (float)((k * n) % len) / (float)len;
    float v  = (float)mid + (float)amp * sinf(ph);
    s_tone[n] = (uint16_t)floorf(v + 0.5f);
  }
  if (HAL_DAC_Start_DMA(&hdac2, DAC_CHANNEL_1, (uint32_t *)s_tone, len, DAC_ALIGN_12B_R) != HAL_OK)
  {
    return BE_ERR_HW;
  }
  return BE_OK;
}

int be_dc(uint32_t code)
{
  if (code > BENCH_DAC_MAX_CODE)
  {
    return BE_ERR_ARG;
  }
  (void)HAL_DAC_Stop_DMA(&hdac2, DAC_CHANNEL_1);
  if ((HAL_DAC_SetValue(&hdac2, DAC_CHANNEL_1, DAC_ALIGN_12B_R, code) != HAL_OK) ||
      (HAL_DAC_Start(&hdac2, DAC_CHANNEL_1) != HAL_OK))
  {
    return BE_ERR_HW;
  }
  return BE_OK;
}

int16_t *be_buf(unsigned which)
{
  return s_buf[(which != 0U) ? 1U : 0U];
}

int be_capture(uint32_t n, uint32_t skip_blocks, uint32_t *miss)
{
  if ((n == 0U) || (n > BENCH_MAX_CAPTURE) || (s_streaming == 0U))
  {
    return BE_ERR_ARG;
  }
  s_cap_n = n;
  s_cap_got = 0U;
  s_cap_skip = skip_blocks;
  s_cap_miss = 0U;
  __DMB();
  s_cap_active = 1U;

  /* blocks needed * 0.64 ms, plus margin */
  uint32_t blocks = skip_blocks + (n + BENCH_BLOCK - 1U) / BENCH_BLOCK + 2U;
  uint32_t timeout_ms = (blocks * BENCH_BLOCK * 1000U) / BENCH_FS_HZ + 50U;
  uint32_t t0 = HAL_GetTick();
  while (s_cap_active != 0U)
  {
    if ((HAL_GetTick() - t0) > timeout_ms)
    {
      s_cap_active = 0U;
      return BE_ERR_TIMEOUT;
    }
  }
  *miss = s_cap_miss;
  return BE_OK;
}

int be_xfer(uint32_t n)
{
  if ((n == 0U) || (n > BENCH_MAX_CAPTURE))
  {
    return BE_ERR_ARG;
  }
  stream_stop();
  const uint8_t was_dma = fmac_fir_is_dma();
  (void)fmac_fir_set_dma(0U);               /* XFER always uses the CPU path */
  int rc = BE_OK;
  if ((fmac_fir_restart() != 0) || (fmac_fir_run(s_buf[0], s_buf[1], n) != 0))
  {
    rc = BE_ERR_HW;
  }
  s_fmac_sr |= fmac_fir_read_errors();
  (void)fmac_fir_set_dma(was_dma);
  int rc2 = stream_start();
  return (rc != BE_OK) ? rc : rc2;
}

int be_bench(uint32_t n, be_bench_t *res)
{
  const int16_t *h;
  uint16_t p;
  uint8_t r, clip;
  arm_fir_instance_q15 fir;
  int rc = BE_OK;

  if ((n == 0U) || (n > BENCH_MAX_BENCH_N))
  {
    return BE_ERR_ARG;
  }
  fmac_fir_get(&h, &p, &r, &clip);
  {
    const int16_t *ia;
    uint16_t iq;
    fmac_fir_get_iir(&ia, &iq);
    if (iq != 0U)
    {
      return BE_ERR_UNSUP;      /* BENCH compares FIR implementations only */
    }
  }
  stream_stop();
  const uint8_t was_dma = fmac_fir_is_dma();
  (void)fmac_fir_set_dma(0U);               /* BENCH measures the CPU (polling) path */

  /* Deterministic input, +/- 1/4 full scale, so neither implementation saturates. */
  uint32_t lcg = 12345U;
  for (uint32_t i = 0U; i < n; i++)
  {
    lcg = lcg * 1664525U + 1013904223U;
    s_bench_in[i] = (int16_t)((int32_t)(lcg >> 16) - 32768) / 4;
  }

  memset(res, 0, sizeof(*res));
  res->n = n;
  res->taps = p;

  /* Interrupts off while timing, so only the filter code is counted. Each variant runs
   * twice from zero state; the second (warm flash cache) run is the one reported. */
  uint32_t t0, t1;
  for (int pass = 0; pass < 2; pass++)
  {
    if (fmac_fir_restart() != 0) { rc = BE_ERR_HW; break; }
    __disable_irq();
    t0 = DWT->CYCCNT;
    int frc = fmac_fir_run(s_bench_in, s_bench_fmac, n);
    t1 = DWT->CYCCNT;
    __enable_irq();
    if (frc != 0) { rc = BE_ERR_HW; break; }
    res->fmac_cyc = t1 - t0;
  }

  if (rc == BE_OK)
  {
    for (int pass = 0; pass < 2; pass++)
    {
      (void)fir_model_init(&s_model, h, p, r, clip);
      __disable_irq();
      t0 = DWT->CYCCNT;
      fir_model_run(&s_model, s_bench_in, s_bench_ref, n);
      t1 = DWT->CYCCNT;
      __enable_irq();
      res->model_cyc = t1 - t0;
    }
    for (uint32_t i = 0U; i < n; i++)
    {
      int32_t d = (int32_t)s_bench_fmac[i] - (int32_t)s_bench_ref[i];
      if (d < 0) { d = -d; }
      if (d > res->model_maxdiff) { res->model_maxdiff = d; }
    }

    /* CMSIS-DSP wants the taps time-reversed and an even count >= 4: pad with a zero tap
     * b[p] = 0, which does not change the output. */
    uint16_t nt = p;
    if ((nt & 1U) != 0U) { nt++; }
    if (nt < 4U) { nt = 4U; }
    for (uint16_t k = 0U; k < nt; k++)
    {
      s_cmsis_coeffs[k] = (k < (uint16_t)(nt - p)) ? (q15_t)0 : (q15_t)h[nt - 1U - k];
    }
    for (int pass = 0; pass < 2; pass++)
    {
      if (arm_fir_init_q15(&fir, nt, s_cmsis_coeffs, s_cmsis_state, n) != ARM_MATH_SUCCESS)
      {
        rc = BE_ERR_HW;
        break;
      }
      __disable_irq();
      t0 = DWT->CYCCNT;
      arm_fir_q15(&fir, s_bench_in, s_bench_ref, n);
      t1 = DWT->CYCCNT;
      __enable_irq();
      res->cmsis_cyc = t1 - t0;
    }
    /* CMSIS applies no 2^r gain, so compare only for r = 0. */
    if ((rc == BE_OK) && (r == 0U))
    {
      for (uint32_t i = 0U; i < n; i++)
      {
        int32_t d = (int32_t)s_bench_fmac[i] - (int32_t)s_bench_ref[i];
        if (d < 0) { d = -d; }
        if (d > res->cmsis_maxdiff) { res->cmsis_maxdiff = d; }
      }
    }
    else if (rc == BE_OK)
    {
      res->cmsis_maxdiff = -1;
    }
  }

  (void)fmac_fir_set_dma(was_dma);
  int rc2 = stream_start();
  return (rc != BE_OK) ? rc : rc2;
}

/* LMS filter callbacks. The FMAC one replaces the coefficients and preloads the history every block. */
typedef struct { uint32_t cyc; } lms_ctx_t;

static int lms_filter_fmac(void *ctx, const int16_t *w, uint16_t taps, const int16_t *hist,
                           const int16_t *x, int16_t *y, uint32_t n)
{
  lms_ctx_t *c = (lms_ctx_t *)ctx;
  uint32_t t0 = DWT->CYCCNT;
  int rc = 0;
  if ((fmac_fir_configure_hist(w, taps, 0U, 1U, hist) != 0) || (fmac_fir_run(x, y, n) != 0))
  {
    rc = -1;
  }
  s_fmac_sr |= fmac_fir_read_errors();
  c->cyc += DWT->CYCCNT - t0;
  return rc;
}

static int lms_filter_cpu(void *ctx, const int16_t *w, uint16_t taps, const int16_t *hist,
                          const int16_t *x, int16_t *y, uint32_t n)
{
  lms_ctx_t *c = (lms_ctx_t *)ctx;
  uint32_t t0 = DWT->CYCCNT;
  int rc = lms_filter_model(NULL, w, taps, hist, x, y, n);
  c->cyc += DWT->CYCCNT - t0;
  return rc;
}

int be_lms(uint32_t n, uint16_t taps, uint8_t shift, uint8_t use_fmac, be_lms_t *res)
{
  static lms_t l;
  static int16_t keep_b[BENCH_MAX_TAPS];
  static int16_t keep_a[BENCH_MAX_IIR_Q];
  lms_ctx_t ctx = { 0U };

  if ((n == 0U) || (n > BENCH_MAX_CAPTURE) || ((n % LMS_BLOCK) != 0U) || (lms_init(&l, taps, shift) != 0))
  {
    return BE_ERR_ARG;
  }
  stream_stop();

  /* The LMS run overwrites the FMAC coefficients: remember the stream's filter and put it back. */
  const int16_t *h, *a;
  uint16_t p, q;
  uint8_t r, clip;
  fmac_fir_get(&h, &p, &r, &clip);
  fmac_fir_get_iir(&a, &q);
  memcpy(keep_b, h, (size_t)p * sizeof(int16_t));
  memcpy(keep_a, a, (size_t)q * sizeof(int16_t));
  const uint8_t was_dma = fmac_fir_is_dma();
  (void)fmac_fir_set_dma(0U);                /* CPU access for the block-by-block reconfiguration */

  uint32_t t0 = DWT->CYCCNT;
  int rc = lms_run(&l, s_buf[0], s_buf[1], s_buf[1], n,
                   (use_fmac != 0U) ? lms_filter_fmac : lms_filter_cpu, &ctx);
  uint32_t t1 = DWT->CYCCNT;

  memset(res, 0, sizeof(*res));
  memcpy(res->w, l.w, sizeof(l.w));
  res->taps = taps;
  res->cyc_total = t1 - t0;
  res->cyc_filter = ctx.cyc;

  int rc2 = (q != 0U) ? fmac_fir_configure_iir(keep_b, p, keep_a, q, r, clip)
                      : fmac_fir_configure(keep_b, p, r, clip);
  (void)fmac_fir_set_dma(was_dma);
  int rc3 = stream_start();
  if (rc != 0)  { return BE_ERR_HW; }
  if (rc2 != 0) { return BE_ERR_HW; }
  return rc3;
}

void be_get_stats(be_stats_t *st)
{
  __disable_irq();
  uint32_t blocks = s_blocks;
  uint64_t sum = s_cyc_sum;
  st->deadline_miss = s_miss;
  st->cyc_max       = s_cyc_max;
  st->dma_mode      = fmac_fir_is_dma();
  st->fmac_timeouts = s_fmac_to;
  st->fmac_sr       = s_fmac_sr;
  __enable_irq();
  st->blocks  = blocks;
  st->cyc_avg = (blocks != 0U) ? (uint32_t)(sum / blocks) : 0U;
  st->budget  = BENCH_BLOCK_BUDGET_CYC;
  st->adc_ovr = (__HAL_ADC_GET_FLAG(&hadc1, ADC_FLAG_OVR) != 0U) ? 1U : 0U;
  st->dac_udr = ((DAC2->SR & DAC_SR_DMAUDR1) != 0U) ? 1U : 0U;
}

void be_reset_stats(void)
{
  __disable_irq();
  s_blocks = 0U;
  s_cyc_sum = 0U;
  s_miss = 0U;
  s_cyc_max = 0U;
  s_fmac_to = 0U;
  s_fmac_sr = 0U;
  __enable_irq();
  __HAL_ADC_CLEAR_FLAG(&hadc1, ADC_FLAG_OVR);
  DAC2->SR = DAC_SR_DMAUDR1;                  /* rc_w1: writing 1 clears it */
}

/* ------------------------------------------------------------------ UART byte I/O for cmd.c */
static int io_get_byte(void)
{
  UART_HandleTypeDef *u = &hcom_uart[COM1];
  if (__HAL_UART_GET_FLAG(u, UART_FLAG_ORE) != 0U)
  {
    __HAL_UART_CLEAR_OREFLAG(u);
  }
  if (__HAL_UART_GET_FLAG(u, UART_FLAG_RXNE) != 0U)
  {
    return (int)(u->Instance->RDR & 0xFFU);
  }
  return -1;
}

static void io_write(const void *buf, uint32_t len)
{
  const uint8_t *p = (const uint8_t *)buf;
  while (len != 0U)
  {
    uint16_t chunk = (len > 4096U) ? 4096U : (uint16_t)len;
    (void)HAL_UART_Transmit(&hcom_uart[COM1], (uint8_t *)p, chunk, 2000U);
    p += chunk;
    len -= chunk;
  }
}

static int io_read_exact(void *buf, uint32_t len, uint32_t timeout_ms)
{
  uint8_t *p = (uint8_t *)buf;
  if (__HAL_UART_GET_FLAG(&hcom_uart[COM1], UART_FLAG_ORE) != 0U)
  {
    __HAL_UART_CLEAR_OREFLAG(&hcom_uart[COM1]);
  }
  while (len != 0U)
  {
    uint16_t chunk = (len > 4096U) ? 4096U : (uint16_t)len;
    if (HAL_UART_Receive(&hcom_uart[COM1], p, chunk, timeout_ms) != HAL_OK)
    {
      return -1;
    }
    p += chunk;
    len -= chunk;
  }
  return 0;
}

static const cmd_io_t s_io = { io_get_byte, io_write, io_read_exact };

const cmd_io_t *be_target_io(void)
{
  return &s_io;
}
