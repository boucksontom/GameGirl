#include "main.h"
#include "link.h"

#define RING_SIZE 256   /* puissance de 2 */

static volatile uint8_t ring[RING_SIZE];
static volatile uint16_t head = 0;   /* écrit par l'interruption seulement */
static volatile uint16_t tail = 0;   /* écrit par link_read() seulement */

static char partial[LINK_LINE_MAX];
static uint8_t length = 0;
static bool overflow = false;   /* ligne trop longue : ignorée jusqu'à sa fin */

void link_rx_byte(uint8_t c)
{
    if ((uint16_t)(head - tail) < RING_SIZE)
    {
        ring[head % RING_SIZE] = c;
        head++;
    }
}

bool link_read(char line[LINK_LINE_MAX])
{
    while (tail != head)
    {
        char c = (char)ring[tail % RING_SIZE];
        tail++;

        if (c == '\n' || c == '\r')
        {
            bool command = !overflow && length > 1 && partial[0] == '@';
            for (uint8_t i = 1; command && i < length; i++)
                line[i - 1] = partial[i];
            if (command)
                line[length - 1] = '\0';
            length = 0;
            overflow = false;
            if (command)
                return true;
        }
        else if (length < LINK_LINE_MAX)
            partial[length++] = c;
        else
            overflow = true;
    }
    return false;
}

void link_flush(void)
{
    tail = head;
    length = 0;
    overflow = false;
}

#ifdef __arm__
void link_init(void)
{
    /* RXNEIE seul : HAL_UART_Transmit() continue d'émettre par scrutation */
    HAL_NVIC_SetPriority(USART1_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    SET_BIT(USART1->CR1, USART_CR1_RXNEIE);
}

/* Absent de stm32f4xx_it.c tant que l'interruption USART1 n'est pas dans le
 * .ioc : si on l'y ajoute, supprimer ce handler (sinon double définition). */
void USART1_IRQHandler(void)
{
#ifdef STM32H743xx
    uint32_t isr = USART1->ISR;
    if (isr & USART_ISR_RXNE_RXFNE)
        link_rx_byte((uint8_t)USART1->RDR);
    if (isr & USART_ISR_ORE)
        USART1->ICR = USART_ICR_ORECF;
#else
    uint32_t sr = USART1->SR;
    if (sr & (USART_SR_RXNE | USART_SR_ORE))
    {
        uint8_t c = (uint8_t)USART1->DR;   /* lire SR puis DR acquitte aussi ORE */
        if (sr & USART_SR_RXNE)
            link_rx_byte(c);
    }
#endif
}
#else
void link_init(void) {}
#endif
