# GameGirl v2 : carte

Schéma complet (ERC sans erreur) et carte de 120 x 122 mm. État du routage : voir la fin.

## Contenu

| Fonction | Choix | Réserve pour la suite |
|---|---|---|
| Processeur | STM32H743ZIT6 (400 MHz) ou STM32F429ZIT6, même empreinte | 2 Mo de flash, 1 Mo de RAM |
| Mémoire | SDRAM 8 Mo | A12 câblée : 32 Mo sans changer la carte |
| USB, Wi-Fi, Bluetooth LE | ESP32-S3-WROOM-1-N16R8 sur l'USB-C | 16 Mo de flash, 8 Mo de PSRAM, broches sur J14 |
| Alimentation | chargeur BQ24074 (jeu et charge en même temps), 3,3 V 2 A TPS63020 | courant USB choisi par l'ESP32 : 0,5 ou 1,3 A |
| Batterie | jauge MAX17048, protection contre l'inversion | |
| Écran | celui de la v1 | J17 : 40 broches standard, 4,3 à 7 pouces ; J18 : tactile |
| Commandes | deux sticks, L, R, L2, R2, HOME, volume, vibreur, 4 LED RGB | |
| Son | 2 haut-parleurs MAX98357A, casque et micro TLV320AIC3100, buzzer | |
| Capteurs | mouvement LSM6DS3TR-C, lumière LTR-303 | Qwiic J11 |
| Stockage, NFC | microSD J9, module PN532 sur J8 | |
| Extension | J13 (STM32, 2 x 10), J14 (ESP32, 2 x 8) | 3,3 V protégé à 0,5 A |

## I2C3 (PA8 / PC9)

| Adresse | Composant |
|---|---|
| 0x18 | codec TLV320AIC3100 |
| 0x20 | TCA9555 (boutons, resets, INT sur PC13) |
| 0x29 | lumière LTR-303 |
| 0x36 | jauge MAX17048 |
| 0x6A | mouvement LSM6DS3TR-C |

Le PN532 est sur l'I2C de l'ESP32. P15 à P17 du TCA9555 donnent la révision de la carte (110) : le programme peut reconnaître les versions futures.

## Avant de brancher

- **CTN 10 kΩ obligatoire sur J7** : sans elle, la batterie ne charge pas.
- J2 : broche 1 = GND, broche 2 = +. La note de la v1 disait l'inverse.
- Un seul écran à la fois. Comparer le brochage de la dalle à J17 et J18 : il varie d'un fabricant à l'autre.
- ILIM_HI (IO7 de l'ESP32) reste bas tant que le chargeur n'annonce pas 1,5 A.

## Logiciel

- STM32H743 : `make -C firmware/h7`. STM32F429 : `make -C firmware`. Mêmes jeux ; le flasher refuse le fichier de l'autre puce.
- ESP32 : `esp32/gamegirl_link`, prêt pour cette carte.
- À écrire : microSD, son I2S, capteurs, TCA9555, jauge, second stick, LED, grand écran.

## État de la carte

Routée en 6 couches : signaux / masse / signaux / signaux / 3,3 V / signaux.

| Contrôle | Résultat |
|---|---|
| DRC | 0 erreur, 0 liaison manquante |
| Concordance avec le schéma | bonne, 4 écarts de nom sur des broches libres de J6 |
| Chute de tension calculée à 2 A | 50 mV sur la batterie, 47 mV sur VSW |

Les 94 avertissements DRC concernent surtout la sérigraphie.

**Routage automatique, non relu et jamais fabriqué.** Avant de commander :

1. Faire relire l'alimentation (U1, U7) et le schéma par quelqu'un du métier.
2. Vérifier le sens et le stock de chaque composant chez le fabricant. Sans référence LCSC : J3, J4, J7, J8, J13, J14, L1, U6.
3. Commander un seul prototype. L'allumer sans batterie, sur une alimentation limitée à 200 mA, et mesurer le 3,3 V avant tout le reste.
4. Redessiner le boîtier : la carte passe de 74 à 120 mm de large.
