#ifndef __MAIN_H
#define __MAIN_H

/* Remplace Inc/main.h quand le firmware est compilé pour le STM32H743 de la
 * carte v2 (h7/Makefile). Engine/ et Game/ sont communs aux deux puces. */

#include "stm32h7xx_hal.h"
#include "ili9341.h"

/* Mêmes index que Inc/main.h. Le VREFINT vient de l'ADC3 (h7/main.c). */
#define ADC_IDX_JOY_Y    0   /* PA5 */
#define ADC_IDX_JOY_X    1   /* PC3 */
#define ADC_IDX_VBAT     2   /* PA1 = VBAT_SENSE (VSW / 2) */
#define ADC_IDX_VREFINT  3
#define ADC_NB_CHANNELS  4

extern volatile uint16_t adc_values[ADC_NB_CHANNELS];

void Error_Handler(void);

/* Étalonnage d'usine en 16 bits, ramené aux 12 bits de adc_values[] */
#define VREFINT_CAL (*(const uint16_t *)0x1FF1E860UL / 16)

/* PB14 porte TIM12 sur AF2 au lieu de AF9 */
#define GPIO_AF9_TIM12 GPIO_AF2_TIM12

/* Sur le H7, les drapeaux de réveil ont leur propre registre : power.c doit
 * les effacer avec les autres, sinon la mise en veille ressort aussitôt */
#define PWR_FLAG_WU 0
#undef __HAL_PWR_CLEAR_FLAG
#define __HAL_PWR_CLEAR_FLAG(flag) \
  do { SET_BIT(PWR->CPUCR, PWR_CPUCR_CSSF); PWR->WKUPCR = 0x3FU; } while (0)

#endif /* __MAIN_H */
