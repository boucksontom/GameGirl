#ifndef __MAIN_H
#define __MAIN_H

/* Remplace Inc/main.h et la HAL quand le firmware est compilé sur ordinateur :
 * juste ce que Engine/ et Game/ utilisent. Implémentation dans sim.c. */

#include <stdint.h>
#include <stddef.h>

/* ---- Mémoires ---------------------------------------------------------------- */

extern uint32_t sim_sdram[];
extern uint32_t sim_flash[];          /* secteur 11, gardé dans un fichier */
extern const uint16_t sim_flash_kb;

#define SDRAM_ADDR_1    ((uintptr_t)sim_sdram)
#define SECTOR_ADDR     ((uintptr_t)sim_flash)
#define FLASHSIZE_BASE  (&sim_flash_kb)
#define VREFINT_CAL     1500          /* adc_values[ADC_IDX_VREFINT] à 3,3 V */

/* ---- Général ----------------------------------------------------------------- */

typedef enum { HAL_OK = 0, HAL_ERROR } HAL_StatusTypeDef;

#define HAL_MAX_DELAY 0xFFFFFFFFU
extern volatile uint32_t uwTick;
#define uwTickFreq 1U

uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);          /* game_exit.c */
void HAL_IncTick(void);               /* buzzer.c */

/* Les « interruptions » arrivent d'un autre thread : les masquer = un verrou */
void __disable_irq(void);
void __enable_irq(void);

/* ---- GPIO -------------------------------------------------------------------- */

typedef struct { int port; } GPIO_TypeDef;
typedef enum { GPIO_PIN_RESET = 0, GPIO_PIN_SET } GPIO_PinState;
typedef struct { uint32_t Pin, Mode, Pull, Speed, Alternate; } GPIO_InitTypeDef;

extern GPIO_TypeDef sim_gpioa, sim_gpiob, sim_gpioe;
#define GPIOA (&sim_gpioa)
#define GPIOB (&sim_gpiob)
#define GPIOE (&sim_gpioe)
#define GPIO_PIN_0  0x0001U
#define GPIO_PIN_2  0x0004U
#define GPIO_PIN_4  0x0010U
#define GPIO_PIN_14 0x4000U
enum { GPIO_MODE_INPUT, GPIO_MODE_AF_PP, GPIO_MODE_IT_RISING };
enum { GPIO_NOPULL, GPIO_PULLUP, GPIO_PULLDOWN };
enum { GPIO_SPEED_FREQ_LOW, GPIO_AF9_TIM12 };

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin);
#define HAL_GPIO_Init(port, init)       ((void)(init))
#define HAL_GPIO_EXTI_IRQHandler(pin)   ((void)(pin))
#define __HAL_RCC_GPIOB_CLK_ENABLE()
#define __HAL_RCC_GPIOE_CLK_ENABLE()
#define __HAL_RCC_TIM12_CLK_ENABLE()

/* ---- Timers (rétroéclairage, buzzer) ----------------------------------------- */

typedef struct { volatile uint32_t ARR, CCR1, EGR; } TIM_TypeDef;
typedef struct {
    TIM_TypeDef *Instance;
    struct { uint32_t Prescaler, CounterMode, Period, ClockDivision, AutoReloadPreload; } Init;
} TIM_HandleTypeDef;
typedef struct { uint32_t OCMode, Pulse, OCPolarity, OCFastMode; } TIM_OC_InitTypeDef;

extern TIM_TypeDef sim_tim3, sim_tim12;
#define TIM12 (&sim_tim12)
enum { TIM_CHANNEL_1, TIM_COUNTERMODE_UP, TIM_CLOCKDIVISION_DIV1, TIM_AUTORELOAD_PRELOAD_ENABLE,
       TIM_OCMODE_PWM1, TIM_OCPOLARITY_HIGH, TIM_OCFAST_DISABLE, TIM_EGR_UG };

#define __HAL_TIM_SET_COMPARE(h, ch, v)   ((h)->Instance->CCR1 = (v))
#define __HAL_TIM_SET_AUTORELOAD(h, v)    ((h)->Instance->ARR = (v))
#define __HAL_TIM_GET_AUTORELOAD(h)       ((h)->Instance->ARR)
#define HAL_TIM_PWM_Init(h)               ((h)->Instance->ARR = (h)->Init.Period)
#define HAL_TIM_PWM_ConfigChannel(h, oc, ch) ((h)->Instance->CCR1 = (oc)->Pulse)
#define HAL_TIM_PWM_Start(h, ch)          ((void)(h))
#define HAL_TIM_PWM_Stop(h, ch)           ((h)->Instance->CCR1 = 0)

typedef struct { uint32_t CFGR; } RCC_TypeDef;
extern RCC_TypeDef sim_rcc;
#define RCC (&sim_rcc)
#define RCC_CFGR_PPRE1 0U
#define RCC_HCLK_DIV1  0U
#define HAL_RCC_GetPCLK1Freq() 64000000U

/* ---- Écran ------------------------------------------------------------------- */

typedef struct { volatile uint32_t SRCR; } LTDC_TypeDef;
typedef struct { LTDC_TypeDef *Instance; } LTDC_HandleTypeDef;
#define LTDC_SRCR_VBR 2U
#define LTDC_RELOAD_VERTICAL_BLANKING LTDC_SRCR_VBR
#define HAL_LTDC_SetAddress_NoReload(h, addr, layer) sim_ltdc_address((uint32_t)(addr))
#define HAL_LTDC_Reload(h, mode) ((h)->Instance->SRCR = (mode))
void sim_ltdc_address(uint32_t addr);

#define ili9341_Init()          ((void)0)
#define ili9341_DisplayOff()    ((void)0)
#define ili9341_WriteReg(reg)   ((void)(reg))

/* ---- Flash ------------------------------------------------------------------- */

typedef struct { uint32_t TypeErase, Sector, NbSectors, VoltageRange; } FLASH_EraseInitTypeDef;
enum { FLASH_SECTOR_11 = 11, FLASH_TYPEERASE_SECTORS, FLASH_VOLTAGE_RANGE_3, FLASH_TYPEPROGRAM_WORD };
HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *erase, uint32_t *err);
HAL_StatusTypeDef HAL_FLASH_Program(uint32_t type, uint32_t addr, uint64_t value);
#define HAL_FLASH_Unlock() ((void)0)
void HAL_FLASH_Lock(void);

/* ---- Veille ------------------------------------------------------------------ */

typedef struct { uint32_t CTRL; } SysTick_Type;
typedef struct { uint32_t ICER[8], ICPR[8]; } NVIC_Type;
typedef struct { uint32_t ICSR; } SCB_Type;
extern SysTick_Type sim_systick;
extern NVIC_Type sim_nvic;
extern SCB_Type sim_scb;
#define SysTick (&sim_systick)
#define NVIC    (&sim_nvic)
#define SCB     (&sim_scb)
#define SCB_ICSR_PENDSTCLR_Msk 0U
#define EXTI4_IRQn 0
#define HAL_NVIC_SetPriority(irq, a, b) ((void)0)
#define HAL_NVIC_EnableIRQ(irq)         ((void)0)
#define PWR_WAKEUP_PIN1 0
#define PWR_FLAG_WU 0
#define PWR_FLAG_SB 0
#define HAL_PWR_DisableWakeUpPin(pin)   ((void)0)
#define HAL_PWR_EnableWakeUpPin(pin)    ((void)0)
#define __HAL_PWR_CLEAR_FLAG(flag)      ((void)0)
void HAL_PWR_EnterSTANDBYMode(void);

/* ---- ADC : mêmes index que Inc/main.h ---------------------------------------- */

#define ADC_IDX_JOY_Y    0
#define ADC_IDX_JOY_X    1
#define ADC_IDX_VBAT     2
#define ADC_IDX_VREFINT  3
#define ADC_NB_CHANNELS  4
extern volatile uint16_t adc_values[ADC_NB_CHANNELS];

#endif /* __MAIN_H */
