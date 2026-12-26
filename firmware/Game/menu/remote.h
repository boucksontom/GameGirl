#ifndef __REMOTE_H
#define __REMOTE_H

#include <stdbool.h>

/* Commandes reçues de l'ESP32 (link.h), traitées seulement dans le menu et
 * l'écran de mise à jour, jamais pendant une partie :
 *
 *   @PING            -> @OK GAMEGIRL
 *   @NFC <carte>     lance un jeu (voir card_games[] dans remote.c) ; FACILE
 *                    et NORMAL changent de mode. La carte FILOU débloque Filou.
 *   @SCORES          -> une ligne @SCORE <jeu> <record> par jeu, puis @OK SCORES
 *   @WIFI <réseau> <mot de passe>   affichés sur l'écran de mise à jour
 *   @UPDATE          -> @OK UPDATE puis bootloader, ou @ERR BATTERY
 *
 * La console envoie @WIFI ON / @WIFI OFF en entrant et en sortant de l'écran
 * de mise à jour : le Wi-Fi reste coupé le reste du temps. */

/* À appeler à chaque tour de boucle. in_menu : les cartes peuvent lancer un
 * jeu ; sinon elles répondent @ERR BUSY (un jeu ne se lance pas dans un autre) */
void remote_poll(bool in_menu);

/* Allume ou coupe le Wi-Fi de l'ESP32 */
void remote_wifi_set(bool on);

/* "<réseau> <mot de passe>" annoncé par l'ESP32, "" s'il est absent ou coupé */
const char *remote_wifi(void);

#endif /* __REMOTE_H */
