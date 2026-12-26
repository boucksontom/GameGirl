#include <stdio.h>
#include <string.h>
#include "main.h"
#include "battery.h"
#include "buzzer.h"
#include "display.h"
#include "font8x8.h"
#include "input.h"
#include "remote.h"
#include "update.h"
#include "update_screen.h"

extern volatile uint8_t button_pressed;

#define MIN_BATTERY  30     /* % */
#define HOLD_MS      2000   /* durée d'appui sur B */
#define FRAME_MS     50
#define BAR_COL      5
#define BAR_LEN      20

#define COLOR_TITLE  RGB565(210, 80, 215)
#define COLOR_LABEL  RGB565(150, 150, 170)
#define COLOR_BAR    RGB565(50, 50, 65)

static void draw_centered(uint8_t row, const char *text, uint16_t fg)
{
    uint16_t col = (LCD_W / FONT_W - strlen(text)) / 2;
    display_draw_string(col * FONT_W, row * FONT_H, text, fg, COLOR_BLACK);
}

bool update_battery_ok(void)
{
    return battery_on_usb() || battery_percent() >= MIN_BATTERY;
}

void update_start(void)
{
    display_clear(COLOR_BLACK);
    draw_centered(10, "MISE A JOUR", COLOR_TITLE);
    draw_centered(15, "L'ecran va devenir blanc :", COLOR_WHITE);
    draw_centered(17, "c'est normal.", COLOR_WHITE);
    draw_centered(21, "Ne pas eteindre la console", COLOR_ORANGE);
    draw_centered(23, "pendant l'envoi.", COLOR_ORANGE);
    display_swap_nopoll();
    printf("\n@OK UPDATE\n");
    buzzer_play(SND_SELECT);

    uint32_t start = HAL_GetTick();
    while (HAL_GetTick() - start < 3000);   /* le temps de lire, sans retour au menu par START */
    update_reboot();
}

static void draw_screen(uint32_t held)
{
    display_clear(COLOR_BLACK);
    draw_centered(2, "MISE A JOUR", COLOR_TITLE);
    draw_centered(3, "-----------", COLOR_TITLE);

    draw_centered(8, "Brancher l'ordinateur", COLOR_WHITE);
    draw_centered(10, "puis passer la console", COLOR_WHITE);
    draw_centered(12, "en mode mise a jour.", COLOR_WHITE);
    draw_centered(15, "Scores et reglages gardes", COLOR_LABEL);

    char ssid[21], password[21], line[31];
    if (sscanf(remote_wifi(), "%20s %20s", ssid, password) == 2)
    {
        draw_centered(18, "ou en Wi-Fi :", COLOR_WHITE);
        draw_centered(20, ssid, COLOR_CYAN);
        snprintf(line, sizeof line, "code %s", password);
        draw_centered(21, line, COLOR_CYAN);
        draw_centered(22, "http://192.168.4.1", COLOR_CYAN);
    }

    if (update_battery_ok())
    {
        draw_centered(26, "MAINTENIR B : DEMARRER", COLOR_WHITE);
        for (uint8_t i = 0; i < BAR_LEN; i++)
            display_draw_char((BAR_COL + i) * FONT_W, 28 * FONT_H, ' ', COLOR_BLACK,
                              i < held * BAR_LEN / HOLD_MS ? COLOR_ORANGE : COLOR_BAR);
    }
    else
    {
        draw_centered(26, "BATTERIE TROP FAIBLE", COLOR_RED);
        draw_centered(28, "brancher le chargeur", COLOR_LABEL);
    }

    draw_centered(38, "BOUTON A : RETOUR", COLOR_LABEL);
    display_swap();
}

void menu_update(void)
{
    uint32_t pressed_at = HAL_GetTick();

    button_pressed = 0;
    remote_wifi_set(true);
    while (!button_pressed)
    {
        uint32_t now = HAL_GetTick();
        if (!button_b())
            pressed_at = now;
        if (now - pressed_at >= HOLD_MS && update_battery_ok())
            update_start();

        draw_screen(now - pressed_at < HOLD_MS ? now - pressed_at : HOLD_MS);
        remote_poll(false);
        HAL_Delay(FRAME_MS);
    }
    remote_wifi_set(false);
    while (button_a())
        HAL_Delay(1);
    HAL_Delay(50);   /* rebonds */
    button_pressed = 0;
}
