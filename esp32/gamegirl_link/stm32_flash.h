#pragma once
#include <Arduino.h>
#include <FS.h>

// Écrit un firmware dans le STM32F429 par son bootloader d'usine (AN3155).
// Même protocole que flasher/bootloader.js. Le STM32 doit déjà être en mode
// mise à jour et `uart` réglé en 8E1. Renvoie nullptr si tout va bien.
const char *stm32_flash(HardwareSerial &uart, File &image, void (*progress)(const char *step, int percent));

// Le fichier ressemble-t-il au firmware ? nullptr si oui
const char *stm32_check_image(File &image);
