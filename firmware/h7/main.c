#include <stdio.h>
#include "main.h"
#include "backlight.h"
#include "buzzer.h"
#include "display.h"
#include "easy.h"
#include "game_exit.h"
#include "input.h"
#include "link.h"
#include "menu.h"
#include "power.h"
#include "remote.h"
#include "update.h"

/* Démarrage sur STM32H743 (carte v2) : 400 MHz depuis l'oscillateur interne.
 * Équivalent de Src/main.c + Src/stm32f4xx_hal_msp.c, mêmes broches. */

LTDC_HandleTypeDef hltdc;
TIM_HandleTypeDef htim3;
static SPI_HandleTypeDef hspi5;
static UART_HandleTypeDef huart1;
static SDRAM_HandleTypeDef hsdram2;
static ADC_HandleTypeDef hadc1, hadc3;
static DMA_HandleTypeDef hdma_adc1;

/* Le DMA n'atteint pas la DTCM : tampon en SRAM1, sans cache (mpu_init) */
volatile uint16_t adc_values[ADC_NB_CHANNELS] __attribute__((section(".dma")));

volatile uint8_t button_pressed = 0;

static void check(HAL_StatusTypeDef status)
{
  if (status != HAL_OK)
    Error_Handler();
}

static void pins(GPIO_TypeDef *port, uint32_t pin, uint32_t mode, uint32_t speed, uint32_t alternate)
{
  GPIO_InitTypeDef gpio = {.Pin = pin, .Mode = mode, .Pull = GPIO_NOPULL, .Speed = speed, .Alternate = alternate};
  HAL_GPIO_Init(port, &gpio);
}

/* ---- Horloges et mémoires ---------------------------------------------------- */

static void clock_init(void)
{
  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY));

  /* HSI 64 MHz / 4 x 50 = 800 MHz, / 2 = 400 MHz */
  RCC_OscInitTypeDef osc = {0};
  osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
  osc.HSIState            = RCC_HSI_DIV1;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.PLL.PLLState        = RCC_PLL_ON;
  osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
  osc.PLL.PLLM            = 4;
  osc.PLL.PLLN            = 50;
  osc.PLL.PLLP            = 2;
  osc.PLL.PLLQ            = 8;
  osc.PLL.PLLR            = 2;
  osc.PLL.PLLRGE          = RCC_PLL1VCIRANGE_3;
  osc.PLL.PLLVCOSEL       = RCC_PLL1VCOWIDE;
  check(HAL_RCC_OscConfig(&osc));

  /* CPU 400 MHz, bus 200 MHz, périphériques 100 MHz (timers 200 MHz) */
  RCC_ClkInitTypeDef clk = {0};
  clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_D1PCLK1 |
                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1;
  clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  clk.SYSCLKDivider  = RCC_SYSCLK_DIV1;
  clk.AHBCLKDivider  = RCC_HCLK_DIV2;
  clk.APB3CLKDivider = RCC_APB3_DIV2;
  clk.APB1CLKDivider = RCC_APB1_DIV2;
  clk.APB2CLKDivider = RCC_APB2_DIV2;
  clk.APB4CLKDivider = RCC_APB4_DIV2;
  check(HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2));

  /* Pixels : 64 / 32 x 96 / 32 = 6 MHz, comme sur le F429. ADC : HSI, 64 MHz */
  RCC_PeriphCLKInitTypeDef periph = {0};
  periph.PeriphClockSelection = RCC_PERIPHCLK_LTDC | RCC_PERIPHCLK_ADC | RCC_PERIPHCLK_CKPER;
  periph.PLL3.PLL3M           = 32;
  periph.PLL3.PLL3N           = 96;
  periph.PLL3.PLL3P           = 2;
  periph.PLL3.PLL3Q           = 2;
  periph.PLL3.PLL3R           = 32;
  periph.PLL3.PLL3RGE         = RCC_PLL3VCIRANGE_1;
  periph.PLL3.PLL3VCOSEL      = RCC_PLL3VCOMEDIUM;
  periph.CkperClockSelection  = RCC_CLKPSOURCE_HSI;
  periph.AdcClockSelection    = RCC_ADCCLKSOURCE_CLKP;
  check(HAL_RCCEx_PeriphCLKConfig(&periph));
}

static void region(uint8_t number, uint32_t base, uint8_t size, uint8_t tex, uint8_t cacheable)
{
  MPU_Region_InitTypeDef r = {0};
  r.Enable           = MPU_REGION_ENABLE;
  r.Number           = number;
  r.BaseAddress      = base;
  r.Size             = size;
  r.AccessPermission = MPU_REGION_FULL_ACCESS;
  r.TypeExtField     = tex;
  r.IsCacheable      = cacheable;
  r.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
  r.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
  r.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
  HAL_MPU_ConfigRegion(&r);
}

/* Après sdram_init() : la zone passe en mémoire normale. Sans cache : le LTDC
 * voit toujours les derniers pixels, et le mode write-through du Cortex-M7 r1p1
 * peut corrompre des données (erratum Arm 1259864). */
static void mpu_init(void)
{
  HAL_MPU_Disable();
  region(0, 0xD0000000UL, MPU_REGION_SIZE_32MB, MPU_TEX_LEVEL1, MPU_ACCESS_NOT_CACHEABLE);
  region(1, 0x30000000UL, MPU_REGION_SIZE_128KB, MPU_TEX_LEVEL1, MPU_ACCESS_NOT_CACHEABLE);
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

static void sdram_command(uint32_t mode, uint32_t refreshes, uint32_t mode_register)
{
  FMC_SDRAM_CommandTypeDef cmd = {
    .CommandMode            = mode,
    .CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK2,
    .AutoRefreshNumber      = refreshes,
    .ModeRegisterDefinition = mode_register,
  };
  check(HAL_SDRAM_SendCommand(&hsdram2, &cmd, 0xFFFF));
}

static void sdram_init(void)
{
  __HAL_RCC_FMC_CLK_ENABLE();
  const uint32_t af = GPIO_MODE_AF_PP, fast = GPIO_SPEED_FREQ_VERY_HIGH;
  pins(GPIOF, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_11 |
       GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15, af, fast, GPIO_AF12_FMC);
  pins(GPIOC, GPIO_PIN_0, af, fast, GPIO_AF12_FMC);
  pins(GPIOG, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_8 | GPIO_PIN_15,
       af, fast, GPIO_AF12_FMC);
  pins(GPIOE, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11 |
       GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15, af, fast, GPIO_AF12_FMC);
  pins(GPIOD, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_14 | GPIO_PIN_15,
       af, fast, GPIO_AF12_FMC);
  pins(GPIOB, GPIO_PIN_5 | GPIO_PIN_6, af, fast, GPIO_AF12_FMC);

  /* 200 MHz / 3 = 66,7 MHz : proche des 64 MHz du F429, mêmes délais */
  hsdram2.Instance                = FMC_SDRAM_DEVICE;
  hsdram2.Init.SDBank             = FMC_SDRAM_BANK2;
  hsdram2.Init.ColumnBitsNumber   = FMC_SDRAM_COLUMN_BITS_NUM_8;
  hsdram2.Init.RowBitsNumber      = FMC_SDRAM_ROW_BITS_NUM_12;
  hsdram2.Init.MemoryDataWidth    = FMC_SDRAM_MEM_BUS_WIDTH_16;
  hsdram2.Init.InternalBankNumber = FMC_SDRAM_INTERN_BANKS_NUM_4;
  hsdram2.Init.CASLatency         = FMC_SDRAM_CAS_LATENCY_3;
  hsdram2.Init.WriteProtection    = FMC_SDRAM_WRITE_PROTECTION_DISABLE;
  hsdram2.Init.SDClockPeriod      = FMC_SDRAM_CLOCK_PERIOD_3;
  hsdram2.Init.ReadBurst          = FMC_SDRAM_RBURST_ENABLE;
  hsdram2.Init.ReadPipeDelay      = FMC_SDRAM_RPIPE_DELAY_1;
  FMC_SDRAM_TimingTypeDef timing = {
    .LoadToActiveDelay = 2, .ExitSelfRefreshDelay = 7, .SelfRefreshTime = 4,
    .RowCycleDelay = 7, .WriteRecoveryTime = 3, .RPDelay = 2, .RCDDelay = 2,
  };
  check(HAL_SDRAM_Init(&hsdram2, &timing));

  sdram_command(FMC_SDRAM_CMD_CLK_ENABLE, 1, 0);
  HAL_Delay(1);
  sdram_command(FMC_SDRAM_CMD_PALL, 1, 0);
  sdram_command(FMC_SDRAM_CMD_AUTOREFRESH_MODE, 8, 0);
  sdram_command(FMC_SDRAM_CMD_LOAD_MODE, 1, 0x0230);   /* CAS 3, rafale de 1 */
  /* 64 ms / 4096 lignes x 66,7 MHz - 20 */
  HAL_SDRAM_ProgramRefreshRate(&hsdram2, 1021);
}

/* ---- Écran ------------------------------------------------------------------- */

static void ltdc_init(void)
{
  __HAL_RCC_LTDC_CLK_ENABLE();
  const uint32_t af = GPIO_MODE_AF_PP, slow = GPIO_SPEED_FREQ_LOW;
  pins(GPIOA, GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_6 | GPIO_PIN_11 | GPIO_PIN_12, af, slow, GPIO_AF14_LTDC);
  pins(GPIOB, GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11, af, slow, GPIO_AF14_LTDC);
  pins(GPIOB, GPIO_PIN_0 | GPIO_PIN_1, af, slow, GPIO_AF9_LTDC);
  pins(GPIOC, GPIO_PIN_6 | GPIO_PIN_7, af, slow, GPIO_AF14_LTDC);
  pins(GPIOD, GPIO_PIN_3, af, slow, GPIO_AF14_LTDC);
  pins(GPIOF, GPIO_PIN_10, af, slow, GPIO_AF14_LTDC);
  pins(GPIOG, GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_11, af, slow, GPIO_AF14_LTDC);
  pins(GPIOG, GPIO_PIN_10 | GPIO_PIN_12, af, slow, GPIO_AF9_LTDC);

  hltdc.Instance                = LTDC;
  hltdc.Init.HSPolarity         = LTDC_HSPOLARITY_AL;
  hltdc.Init.VSPolarity         = LTDC_VSPOLARITY_AL;
  hltdc.Init.DEPolarity         = LTDC_DEPOLARITY_AL;
  hltdc.Init.PCPolarity         = LTDC_PCPOLARITY_IPC;
  hltdc.Init.HorizontalSync     = 9;
  hltdc.Init.VerticalSync       = 1;
  hltdc.Init.AccumulatedHBP     = 29;
  hltdc.Init.AccumulatedVBP     = 3;
  hltdc.Init.AccumulatedActiveW = 269;
  hltdc.Init.AccumulatedActiveH = 323;
  hltdc.Init.TotalWidth         = 279;
  hltdc.Init.TotalHeigh         = 327;
  check(HAL_LTDC_Init(&hltdc));

  LTDC_LayerCfgTypeDef layer = {0};
  layer.WindowX1        = LCD_W;
  layer.WindowY1        = LCD_H;
  layer.PixelFormat     = LTDC_PIXEL_FORMAT_RGB565;
  layer.Alpha           = 255;
  layer.BlendingFactor1 = LTDC_BLENDING_FACTOR1_CA;
  layer.BlendingFactor2 = LTDC_BLENDING_FACTOR2_CA;
  layer.FBStartAdress   = 0xD0000000UL;
  layer.ImageWidth      = LCD_W;
  layer.ImageHeight     = LCD_H;
  check(HAL_LTDC_ConfigLayer(&hltdc, &layer, 0));
}

/* Bus de commande de l'ILI9341 (attendu par ili9341.c) : CS = PC2, D/C = PD13 */
void LCD_IO_Init(void)
{
  if (hspi5.Instance != NULL)
    return;

  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_2, GPIO_PIN_SET);
  pins(GPIOC, GPIO_PIN_2, GPIO_MODE_OUTPUT_PP, GPIO_SPEED_FREQ_MEDIUM, 0);
  pins(GPIOD, GPIO_PIN_13, GPIO_MODE_OUTPUT_PP, GPIO_SPEED_FREQ_MEDIUM, 0);
  pins(GPIOF, GPIO_PIN_7 | GPIO_PIN_9, GPIO_MODE_AF_PP, GPIO_SPEED_FREQ_MEDIUM, GPIO_AF5_SPI5);
  __HAL_RCC_SPI5_CLK_ENABLE();

  /* 100 MHz / 16 = 6,25 MHz (10 MHz max pour l'ILI9341) */
  hspi5.Instance                = SPI5;
  hspi5.Init.Mode               = SPI_MODE_MASTER;
  hspi5.Init.Direction          = SPI_DIRECTION_2LINES_TXONLY;
  hspi5.Init.DataSize           = SPI_DATASIZE_8BIT;
  hspi5.Init.CLKPolarity        = SPI_POLARITY_LOW;
  hspi5.Init.CLKPhase           = SPI_PHASE_1EDGE;
  hspi5.Init.NSS                = SPI_NSS_SOFT;
  hspi5.Init.BaudRatePrescaler  = SPI_BAUDRATEPRESCALER_16;
  hspi5.Init.FirstBit           = SPI_FIRSTBIT_MSB;
  hspi5.Init.TIMode             = SPI_TIMODE_DISABLE;
  hspi5.Init.CRCCalculation     = SPI_CRCCALCULATION_DISABLE;
  hspi5.Init.NSSPMode           = SPI_NSS_PULSE_DISABLE;
  hspi5.Init.FifoThreshold      = SPI_FIFO_THRESHOLD_01DATA;
  hspi5.Init.MasterKeepIOState  = SPI_MASTER_KEEP_IO_STATE_ENABLE;
  check(HAL_SPI_Init(&hspi5));
}

static void lcd_send(uint8_t byte, GPIO_PinState is_data)
{
  HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13, is_data);
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_2, GPIO_PIN_RESET);
  check(HAL_SPI_Transmit(&hspi5, &byte, 1, 100));
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_2, GPIO_PIN_SET);
}

void LCD_IO_WriteData(uint16_t value) { lcd_send((uint8_t)value, GPIO_PIN_SET); }
void LCD_IO_WriteReg(uint8_t reg)     { lcd_send(reg, GPIO_PIN_RESET); }

uint32_t LCD_IO_ReadData(uint16_t reg, uint8_t size)
{
  return 0;   /* sortie de données de l'écran non câblée */
}

void LCD_Delay(uint32_t ms) { HAL_Delay(ms); }

static void backlight_timer_init(void)
{
  __HAL_RCC_TIM3_CLK_ENABLE();
  /* 200 MHz / 10 000 = 20 kHz */
  htim3.Instance               = TIM3;
  htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim3.Init.Period            = 9999;
  htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  check(HAL_TIM_PWM_Init(&htim3));

  TIM_OC_InitTypeDef oc = {
    .OCMode = TIM_OCMODE_PWM1, .Pulse = 10000, .OCPolarity = TIM_OCPOLARITY_HIGH, .OCFastMode = TIM_OCFAST_DISABLE,
  };
  check(HAL_TIM_PWM_ConfigChannel(&htim3, &oc, TIM_CHANNEL_1));
  pins(GPIOB, GPIO_PIN_4, GPIO_MODE_AF_PP, GPIO_SPEED_FREQ_LOW, GPIO_AF2_TIM3);
}

/* ---- Commandes, batterie, liaison série --------------------------------------- */

static void adc_channel(ADC_HandleTypeDef *hadc, uint32_t channel, uint32_t rank)
{
  ADC_ChannelConfTypeDef config = {
    .Channel = channel, .Rank = rank, .SamplingTime = ADC_SAMPLETIME_810CYCLES_5,
    .SingleDiff = ADC_SINGLE_ENDED, .OffsetNumber = ADC_OFFSET_NONE,
  };
  check(HAL_ADC_ConfigChannel(hadc, &config));
}

static void adc_setup(ADC_HandleTypeDef *hadc, ADC_TypeDef *instance, uint32_t conversions, uint32_t data)
{
  hadc->Instance                      = instance;
  hadc->Init.ClockPrescaler           = ADC_CLOCK_ASYNC_DIV4;
  hadc->Init.Resolution               = ADC_RESOLUTION_12B;
  hadc->Init.ScanConvMode             = conversions > 1 ? ADC_SCAN_ENABLE : ADC_SCAN_DISABLE;
  hadc->Init.EOCSelection             = ADC_EOC_SEQ_CONV;
  hadc->Init.ContinuousConvMode       = ENABLE;
  hadc->Init.NbrOfConversion          = conversions;
  hadc->Init.ExternalTrigConv         = ADC_SOFTWARE_START;
  hadc->Init.ExternalTrigConvEdge     = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc->Init.ConversionDataManagement = data;
  hadc->Init.Overrun                  = ADC_OVR_DATA_OVERWRITTEN;
  hadc->Init.LeftBitShift             = ADC_LEFTBITSHIFT_NONE;
  check(HAL_ADC_Init(hadc));
}

static void adc_init(void)
{
  __HAL_RCC_ADC12_CLK_ENABLE();
  __HAL_RCC_ADC3_CLK_ENABLE();
  __HAL_RCC_DMA1_CLK_ENABLE();
  pins(GPIOA, GPIO_PIN_1 | GPIO_PIN_5, GPIO_MODE_ANALOG, GPIO_SPEED_FREQ_LOW, 0);
  pins(GPIOC, GPIO_PIN_3, GPIO_MODE_ANALOG, GPIO_SPEED_FREQ_LOW, 0);

  adc_setup(&hadc1, ADC1, 3, ADC_CONVERSIONDATA_DMA_CIRCULAR);
  adc_channel(&hadc1, ADC_CHANNEL_19, ADC_REGULAR_RANK_1);   /* PA5 */
  adc_channel(&hadc1, ADC_CHANNEL_13, ADC_REGULAR_RANK_2);   /* PC3 */
  adc_channel(&hadc1, ADC_CHANNEL_17, ADC_REGULAR_RANK_3);   /* PA1 */
  adc_setup(&hadc3, ADC3, 1, ADC_CONVERSIONDATA_DR);
  adc_channel(&hadc3, ADC_CHANNEL_VREFINT, ADC_REGULAR_RANK_1);

  hdma_adc1.Instance                 = DMA1_Stream0;
  hdma_adc1.Init.Request             = DMA_REQUEST_ADC1;
  hdma_adc1.Init.Direction           = DMA_PERIPH_TO_MEMORY;
  hdma_adc1.Init.PeriphInc           = DMA_PINC_DISABLE;
  hdma_adc1.Init.MemInc              = DMA_MINC_ENABLE;
  hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
  hdma_adc1.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
  hdma_adc1.Init.Mode                = DMA_CIRCULAR;
  hdma_adc1.Init.Priority            = DMA_PRIORITY_LOW;
  hdma_adc1.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
  check(HAL_DMA_Init(&hdma_adc1));
  __HAL_LINKDMA(&hadc1, DMA_Handle, hdma_adc1);

  check(HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED));
  check(HAL_ADCEx_Calibration_Start(&hadc3, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED));

  /* Avant la première lecture : stick au centre, sinon power.c croit à une action */
  adc_values[ADC_IDX_JOY_X] = adc_values[ADC_IDX_JOY_Y] = JOY_CENTER;
  check(HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_values, 3));
  check(HAL_ADC_Start(&hadc3));
  check(HAL_ADC_PollForConversion(&hadc3, 10));
  adc_values[ADC_IDX_VREFINT] = (uint16_t)ADC3->DR;
  HAL_Delay(2);
}

static void uart_init(void)
{
  __HAL_RCC_USART1_CLK_ENABLE();
  pins(GPIOA, GPIO_PIN_9 | GPIO_PIN_10, GPIO_MODE_AF_PP, GPIO_SPEED_FREQ_MEDIUM, GPIO_AF7_USART1);
  huart1.Instance        = USART1;
  huart1.Init.BaudRate   = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits   = UART_STOPBITS_1;
  huart1.Init.Parity     = UART_PARITY_NONE;
  huart1.Init.Mode       = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl  = UART_HWCONTROL_NONE;
  check(HAL_UART_Init(&huart1));
}

static void gpio_init(void)
{
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();
  __HAL_RCC_SYSCFG_CLK_ENABLE();
  __HAL_RCC_D2SRAM1_CLK_ENABLE();

  pins(GPIOA, GPIO_PIN_0, GPIO_MODE_IT_RISING, GPIO_SPEED_FREQ_LOW, 0);
  HAL_NVIC_SetPriority(EXTI0_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);
}

/* ---- Interruptions ------------------------------------------------------------ */

void SysTick_Handler(void)
{
  HAL_IncTick();
  if (ADC3->CR & ADC_CR_ADSTART)
    adc_values[ADC_IDX_VREFINT] = (uint16_t)ADC3->DR;
}

void EXTI0_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_0);
}

void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
  if (pin == GPIO_PIN_0)
    button_pressed = 1;
  else if (pin == GPIO_PIN_4)   /* START */
    game_exit_request();
}

/* ---- Programme ---------------------------------------------------------------- */

int __io_putchar(int ch)
{
  uint8_t c = ch;
  HAL_UART_Transmit(&huart1, &c, 1, HAL_MAX_DELAY);
  return ch;
}

void Error_Handler(void)
{
  __disable_irq();
  while (1);
}

int main(void)
{
  update_boot_check();   /* avant toute init : peut partir dans le bootloader */

  SCB_EnableICache();
  HAL_Init();
  clock_init();
  gpio_init();
  sdram_init();
  mpu_init();
  SCB_EnableDCache();
  ltdc_init();
  uart_init();
  adc_init();
  backlight_timer_init();

  setvbuf(stdout, NULL, _IONBF, 0);

  backlight_init();
  buzzer_init();
  game_exit_init();
  easy_init();
  link_init();
  buzzer_play(SND_BOOT);

  display_init();
  power_init();
  print_menu();

  while (1)
  {
    if (button_pressed)
    {
      button_pressed = 0;
      buzzer_play(SND_SELECT);
      start_game();
      print_menu();
    }

    joy_mv_t selection = selection_joy();
    if (new_selection())
    {
      menu_move(selection);
      buzzer_play(SND_MOVE);
      print_menu();
    }

    menu_tick();
    remote_poll(true);
    HAL_Delay(100);
  }
}
