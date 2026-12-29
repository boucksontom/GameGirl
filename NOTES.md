# Reprendre le projet

État au 29 décembre 2026. Tout est dans le commit `2dbeb5f`, sauf ce fichier et `PCB-v2/outils/`.

## Où trouver quoi

| Dossier | Contenu | Détails |
|---|---|---|
| `firmware/` | jeux et moteur, puce F429 | `firmware/CLAUDE.md` |
| `firmware/h7/` | démarrage, sauvegarde et mise à jour pour la puce H743 | idem |
| `firmware/sim/` | simulateur sur Mac | idem |
| `flasher/` | page web de flash par USB (Web Serial, donc Chrome ou Edge) | |
| `esp32/gamegirl_link/` | USB, Wi-Fi, NFC, choix du courant de charge | brochage en tête du `.ino` ; protocole dans `firmware/Game/menu/remote.h` |
| `PCB/` | carte v1, inchangée | `PCB/CLAUDE.md` |
| `PCB-v2/` | carte v2 | `PCB-v2/NOTES.md` : composants, I2C, précautions, étapes avant commande |

## Fait et vérifié

- Firmwares F429 et H743 : compilés sans avertissement.
- Simulateur : 30 tests passent. Flasher : 7 tests passent.
- Programme ESP32 : compile pour C3 (module ajouté à une v1) et S3 (carte v2).
- Carte v2 : 0 erreur DRC, 0 liaison manquante, 94 avertissements ; ERC sans erreur.

## Jamais vérifié

- **Rien n'a tourné sur du vrai matériel** : ni le firmware H743, ni le flash par USB ou Wi-Fi, ni le NFC.
- Le schéma, l'alimentation et le routage automatique de la v2 n'ont été relus par personne.
- Le brochage de J17 et J18 n'a été comparé à aucune dalle précise.

## À faire, dans l'ordre conseillé

1. Écrire les pilotes microSD et son I2S (possible sans la carte).
2. Pilotes TCA9555 (boutons), jauge MAX17048, second stick, capteurs, LED, vibreur, puis grand écran.
3. Faire relire l'alimentation (U1, U7) et le schéma.
4. Trouver les références LCSC manquantes : J3, J4, J7, J8, J13, J14, L1, U6.
5. Générer les fichiers de fabrication (aucun n'existe) et commander un seul prototype.
6. Redessiner le boîtier : 120 x 122 mm, contre 74 mm de large pour la v1.

## Installer les outils

La chaîne ARM et le cœur ESP32 utilisés étaient dans un dossier temporaire : à réinstaller. Déjà sur le Mac : KiCad 10, Node 22, SDL2, `arduino-cli`.

```sh
brew install --cask gcc-arm-embedded     # testé avec la 16.2.Rel1
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS=https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@4.0.0   # plusieurs Go
arduino-cli lib install 'Adafruit PN532'
```

## Commandes, depuis la racine

```sh
make -C firmware/sim run                 # essayer les jeux sur le Mac
make -C firmware/sim test
make -C firmware                         # F429
make -C firmware/h7                      # H743
node --test flasher/*.test.js            # « node --test flasher/ » échoue avec ce Node
arduino-cli compile -b esp32:esp32:esp32s3:CDCOnBoot=cdc,PartitionScheme=no_ota esp32/gamegirl_link   # esp32c3 pour la v1
```

`CDCOnBoot=cdc` est obligatoire, sinon le programme ESP32 ne compile pas.

## Choix à ne pas défaire sans raison

- **SDRAM non cacheable sur H743** (réglage MPU dans `h7/main.c`) : contourne l'erratum 1259864 du Cortex-M7 r1p1 avec un cache en écriture directe.
- **Sauvegardes H743 dans le dernier secteur de la banque 2** (`0x081E0000`). La flash s'écrit par blocs de 32 octets, d'où l'alignement dans les deux flashers.
- **Le flasher déduit la puce de l'adresse de pile du fichier** et refuse l'autre avant d'effacer. Identifiants : `0x419` F429, `0x450` H743. Même logique dans `flasher/bootloader.js` et `esp32/gamegirl_link/stm32_flash.cpp` : modifier les deux.
- **`BATTERY_USB_MV` à 4270** : le rail USB de la v2 est à 4,4 V.
- **Carte en 6 couches** : le routage en 4 couches restait bloqué à 123 liaisons manquantes.
- **ILIM_HI bas par défaut** : 0,5 A tant que le chargeur n'annonce pas plus.
- Sur une v1 avec module ESP32-C3, le secours par BOOT0 exige PB2 (broche 48) à la masse.

## Retoucher la carte v2

Dans KiCad, modifier le schéma puis « Mettre à jour le PCB ». Contrôle :

```sh
K=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli
$K pcb drc --severity-all --schematic-parity --refill-zones --format json -o /tmp/drc2.json PCB-v2/PCB.kicad_pcb
```

`--schematic-parity` signale 8 écarts connus et sans gravité (broches libres de J6 et champs).

`PCB-v2/outils/` contient mes deux scripts, écrits pour cette carte (dimensions et noms de pistes en dur) :

- `fin/` : routeur qui relie ce qui manque et corrige les conflits, en déplaçant des pistes si besoin. Il lit `In2`, `In3` et les faces externes.
- `ohm.py` : résistance réelle du cuivre des circuits de puissance.

Travailler sur une copie, hors du dépôt :

```sh
cp -R PCB-v2/outils /tmp/route && cp PCB-v2/PCB.kicad_p* /tmp/route && cd /tmp/route
P=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
cc -O3 fin/fin.c -o fin/fin -lm
$K pcb drc --severity-all --refill-zones --format json -o drc2.json PCB.kicad_pcb
$P fin/run.py PCB.kicad_pcb out.kicad_pcb 2000 drc2.json   # 2000 = itérations maximum
$P ohm.py out.kicad_pcb
```

KiCad doit être en français : `run.py` lit les mots « Piste » et « Via » du rapport DRC. Refaire le DRC sur `out.kicad_pcb` avant de remplacer la carte. Le message `create wxApp` est sans effet.
