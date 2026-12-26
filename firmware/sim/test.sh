#!/bin/sh
# Essai automatique, sans fenêtre ni son : chaque jeu se lance avec sa carte
# NFC, dessine autre chose que le menu, puis START y ramène.
cd "$(dirname "$0")/build" || exit 1
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
out=$(mktemp -d ./test.XXXXXX) || exit 1

run() {   # run <nom> <étapes...> : sauvegarde et journal propres à l'essai
  name=$1; shift
  SIM_SAVE="$out/$name.bin" ./gamegirl --script "$@" > "$out/$name.log" 2>&1
}

games="SNAKE PONG 2048 PUISSANCE4 ROCKET TETRIS FLAPPY BRIQUES PACMAN FILOU"
for g in $games; do
  run "$g" wait:1200 "nfc:$g" wait:1500 "shot:$out/$g-1.bmp" a wait:1500 "shot:$out/$g-2.bmp" \
    a right a left up a wait:1500 "shot:$out/$g-3.bmp" start wait:800 "shot:$out/$g-menu.bmp" &
done
run menu wait:1500 "shot:$out/menu.bmp" @PING @SCORES "nfc:INCONNUE" "@$(printf '%060d' 0)" @PING wait:500 &
run save wait:1200 nfc:FACILE wait:500 &
run update wait:1200 down down down down down right wait:600 "shot:$out/reglages.bmp" @UPDATE wait:5000 &
run settings wait:1200 right down down down down a wait:500 down down down down "shot:$out/settings.bmp" \
  right wait:400 "@WIFI GameGirl-A1B2 23456789" wait:300 nfc:SNAKE "shot:$out/update.bmp" b:2600 wait:5000 &
run lowbat mv:3700 wait:1500 @UPDATE wait:500 &
wait
SIM_SAVE="$out/save.bin" ./gamegirl --script wait:1500 "shot:$out/easy.bmp" > "$out/easy.log" 2>&1

fail=0
check() {   # check <texte> <commande...>
  text=$1; shift
  if "$@"; then echo "ok    $text"; else echo "ECHEC $text"; fail=1; fi
}
differ() { [ -s "$1" ] && [ -s "$2" ] && ! cmp -s "$1" "$2"; }

for g in $games; do
  check "$g se lance" differ "$out/$g-1.bmp" "$out/$g-menu.bmp"
  check "$g réagit" differ "$out/$g-1.bmp" "$out/$g-3.bmp"
done
check "deux retours au menu identiques sauf la sélection" differ "$out/SNAKE-menu.bmp" "$out/PONG-menu.bmp"
check "liaison : PING, même après une ligne trop longue" [ "$(grep -c '^@OK GAMEGIRL' "$out/menu.log")" = 2 ]
check "liaison : 8 records" [ "$(grep -c '^@SCORE ' "$out/menu.log")" = 8 ]
check "liaison : carte inconnue refusée" grep -q '^@ERR CARD' "$out/menu.log"
check "mode facile gardé après redémarrage" differ "$out/easy.bmp" "$out/menu.bmp"
check "mise à jour par la liaison" grep -q 'mode mise a jour' "$out/update.log"
check "mise à jour en maintenant B" grep -q 'mode mise a jour' "$out/settings.log"
check "Wi-Fi demandé à l'ouverture de l'écran" grep -q '^@WIFI ON' "$out/settings.log"
check "carte ignorée hors du menu" grep -q '^@ERR BUSY' "$out/settings.log"
check "mise à jour refusée batterie faible" grep -q '^@ERR BATTERY' "$out/lowbat.log"
echo "captures : $PWD/$out"
exit $fail
