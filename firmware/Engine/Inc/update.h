#ifndef __UPDATE_H
#define __UPDATE_H

/* Mise à jour sans ST-LINK : la console redémarre dans le bootloader d'usine
 * du STM32 (ROM, impossible à effacer), qui reçoit le programme sur USART1
 * (J4, protocole AN3155). Éteindre puis rallumer la console annule tout tant
 * que l'écriture n'a pas commencé. */

/* Toute première ligne de main() : lance le bootloader si update_reboot()
 * vient de le demander */
void update_boot_check(void);

/* Redémarre dans le bootloader ; ne revient pas */
void update_reboot(void);

#endif /* __UPDATE_H */
