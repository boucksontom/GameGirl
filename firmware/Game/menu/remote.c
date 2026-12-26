#include <stdio.h>
#include <string.h>
#include "main.h"
#include "battery.h"
#include "buzzer.h"
#include "easy.h"
#include "link.h"
#include "menu.h"
#include "remote.h"
#include "storage.h"
#include "update.h"
#include "update_screen.h"

static char wifi[LINK_LINE_MAX] = "";

static const struct { const char *card; game_id_t game; } card_games[] = {
    {"SNAKE", GAME_SNAKE},   {"PONG", GAME_PONG},       {"2048", GAME_2048},
    {"PUISSANCE4", GAME_PUISSANCE4}, {"ROCKET", GAME_ROCKET}, {"TETRIS", GAME_TETRIS},
    {"FLAPPY", GAME_FLAPPY}, {"BRIQUES", GAME_BRIQUES}, {"PACMAN", GAME_PACMAN},
    {"FILOU", GAME_FILOU},
};

static const struct { const char *name; storage_key_t key; } scores[] = {
    {"SNAKE", STORAGE_BEST_SNAKE},   {"2048", STORAGE_BEST_2048},
    {"ROCKET", STORAGE_BEST_ROCKET}, {"TETRIS", STORAGE_BEST_TETRIS},
    {"FLAPPY", STORAGE_BEST_FLAPPY}, {"BRIQUES", STORAGE_BEST_BRIQUES},
    {"PACMAN", STORAGE_BEST_PACMAN}, {"FILOU", STORAGE_BEST_FILOU},
};

const char *remote_wifi(void)
{
    return wifi;
}

void remote_wifi_set(bool on)
{
    wifi[0] = '\0';
    printf("\n@WIFI %s\n", on ? "ON" : "OFF");
}

static void card(const char *name)
{
    if (strcmp(name, "FACILE") == 0 || strcmp(name, "NORMAL") == 0)
    {
        easy_set(strcmp(name, "FACILE") == 0);
        easy_save();
        buzzer_play(SND_WIN);
        print_menu();
        return;
    }

    for (size_t i = 0; i < sizeof card_games / sizeof card_games[0]; i++)
    {
        if (strcmp(name, card_games[i].card) != 0)
            continue;
        if (card_games[i].game == GAME_FILOU)
            storage_set(STORAGE_FILOU_UNLOCK, 1);
        buzzer_play(SND_POINT);
        menu_launch(card_games[i].game);
        link_flush();   /* cartes posées pendant la partie : oubliées */
        print_menu();
        return;
    }
    buzzer_play(SND_LOSE);
    printf("\n@ERR CARD\n");
}

static void send_scores(void)
{
    for (size_t i = 0; i < sizeof scores / sizeof scores[0]; i++)
    {
        uint32_t v = storage_get(scores[i].key);
        printf("\n@SCORE %s %lu\n", scores[i].name, v == STORAGE_EMPTY ? 0UL : (unsigned long)v);
    }
    printf("\n@OK SCORES\n");
}

void remote_poll(bool in_menu)
{
    char line[LINK_LINE_MAX];

    while (link_read(line))
    {
        if (strcmp(line, "PING") == 0)
            printf("\n@OK GAMEGIRL\n");
        else if (strncmp(line, "NFC ", 4) == 0)
        {
            if (in_menu)
                card(line + 4);
            else
                printf("\n@ERR BUSY\n");
        }
        else if (strcmp(line, "SCORES") == 0)
            send_scores();
        else if (strncmp(line, "WIFI ", 5) == 0)
            snprintf(wifi, sizeof wifi, "%s", line + 5);
        else if (strcmp(line, "UPDATE") == 0)
        {
            if (update_battery_ok())
                update_start();
            printf("\n@ERR BATTERY\n");
        }
        else
            printf("\n@ERR COMMAND\n");
    }
}
