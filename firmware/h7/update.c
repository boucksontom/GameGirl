#include "main.h"
#include "update.h"

#define UPDATE_MAGIC  0x47474D4AUL   /* même marque que Engine/Src/update.c */
#define SYSTEM_MEMORY 0x1FF09800UL   /* bootloader d'usine du STM32H74x (AN2606) */

static void backup_access(void)
{
    __HAL_RCC_RTC_CLK_ENABLE();
    SET_BIT(PWR->CR1, PWR_CR1_DBP);
    while (!(PWR->CR1 & PWR_CR1_DBP));
}

void update_reboot(void)
{
    __disable_irq();
    backup_access();
    RTC->BKP0R = UPDATE_MAGIC;
    __DSB();
    NVIC_SystemReset();
}

void update_boot_check(void)
{
    /* Lancé par le bootloader sans reset : on repart d'un vrai reset */
    if ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI)
        NVIC_SystemReset();

    backup_access();
    if (RTC->BKP0R != UPDATE_MAGIC)
        return;
    RTC->BKP0R = 0;

    SCB->VTOR = SYSTEM_MEMORY;
    uint32_t stack = *(volatile uint32_t *)SYSTEM_MEMORY;
    uint32_t entry = *(volatile uint32_t *)(SYSTEM_MEMORY + 4);
    __DSB();
    __ISB();
    __ASM volatile("msr msp, %0\n bx %1" : : "r"(stack), "r"(entry));
    __builtin_unreachable();
}
