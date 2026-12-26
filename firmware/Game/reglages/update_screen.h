#ifndef __UPDATE_SCREEN_H
#define __UPDATE_SCREEN_H

#include <stdbool.h>

/* Écran « Mise à jour » des réglages (bloquant) */
void menu_update(void);

/* Une coupure pendant l'écriture laisse la console sans programme : il faut
 * l'USB ou assez de batterie */
bool update_battery_ok(void);

/* Affiche les consignes, répond @OK UPDATE et passe au bootloader (ne revient pas) */
void update_start(void);

#endif /* __UPDATE_SCREEN_H */
