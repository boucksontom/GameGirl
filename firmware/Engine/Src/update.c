#include "main.h"
#include "update.h"

#define UPDATE_MAGIC     0x47474D4AUL   /* "GGMJ", dans un registre gardé pendant un reset */
#define SYSTEM_MEMORY    0x1FFF0000UL   /* bootloader d'usine du STM32F42x (AN2606) */

static void backup_access(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    SET_BIT(PWR->CR, PWR_CR_DBP);
    (void)PWR->CR;
}

void update_reboot(void)
{
    __disable_irq();
    backup_access();
    RTC->BKP0R = UPDATE_MAGIC;
    NVIC_SystemReset();
}

void update_boot_check(void)
{
    /* Le bootloader lance le programme par un saut, sans reset : horloges et
     * remappage de la mémoire sont restés les siens. On repart d'un vrai reset. */
    if ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI)
        NVIC_SystemReset();

    __HAL_RCC_SYSCFG_CLK_ENABLE();
    if ((SYSCFG->MEMRMP & SYSCFG_MEMRMP_MEM_MODE) == SYSCFG_MEMRMP_MEM_MODE_0)
        NVIC_SystemReset();

    backup_access();
    if (RTC->BKP0R != UPDATE_MAGIC)
        return;
    RTC->BKP0R = 0;   /* une seule fois : le prochain démarrage est normal */

    __HAL_SYSCFG_REMAPMEMORY_SYSTEMFLASH();
    SCB->VTOR = 0;
    uint32_t stack = *(volatile uint32_t *)SYSTEM_MEMORY;
    uint32_t entry = *(volatile uint32_t *)(SYSTEM_MEMORY + 4);
    __DSB();
    __ISB();
    __ASM volatile("msr msp, %0\n bx %1" : : "r"(stack), "r"(entry));
    __builtin_unreachable();
}
