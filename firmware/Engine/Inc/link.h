#ifndef __LINK_H
#define __LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Liaison avec l'ESP32 (Wi-Fi, NFC, USB) sur USART1 : PA9 / PA10, connecteur
 * J4, 115200 8N1. Des lignes de texte qui commencent par '@' ; tout le reste
 * (les printf) est ignoré par l'autre côté. Commandes : voir remote.h. */

#define LINK_LINE_MAX 48   /* '\0' compris, sans le '@' */

/* Active la réception ; à appeler après MX_USART1_UART_Init() */
void link_init(void);

/* Ligne suivante, sans '@' ni fin de ligne ; false s'il n'y en a pas */
bool link_read(char line[LINK_LINE_MAX]);

/* Oublie ce qui a été reçu */
void link_flush(void);

/* Un octet reçu (interruption USART1, ou simulateur) */
void link_rx_byte(uint8_t c);

#endif /* __LINK_H */
