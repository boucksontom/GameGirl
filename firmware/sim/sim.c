/* GameGirl sur ordinateur : compile Engine/ et Game/ tels quels et remplace le
 * matériel par une fenêtre SDL2. Le firmware tourne dans son propre thread, un
 * autre joue le rôle du SysTick, et le thread principal celui de l'écran.
 * Voir usage() pour les touches. */

#include <SDL.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "main.h"
#include "backlight.h"
#include "buzzer.h"
#include "display.h"
#include "easy.h"
#include "game_exit.h"
#include "input.h"
#include "link.h"
#include "menu.h"
#include "power.h"
#include "remote.h"
#include "update.h"

#define SCALE         2
#define FRAME_MS      (1000.0 * 280 * 328 / 6000000)   /* LTDC : 6 MHz, 280 x 328 points */
#define FLASH_WORDS   (128 * 1024 / 4)
#define AUDIO_HZ      44100

/* ---- Matériel simulé --------------------------------------------------------- */

uint32_t sim_sdram[LCD_W * LCD_H * 2];   /* 4 images de 16 bits : 2 framebuffers, 2 sauvegardes */
uint32_t sim_flash[FLASH_WORDS];
const uint16_t sim_flash_kb = 1024;
GPIO_TypeDef sim_gpioa, sim_gpiob, sim_gpioe;
TIM_TypeDef sim_tim3 = {.ARR = 3199}, sim_tim12;
RCC_TypeDef sim_rcc;
SysTick_Type sim_systick;
NVIC_Type sim_nvic;
SCB_Type sim_scb;
static LTDC_TypeDef ltdc;

LTDC_HandleTypeDef hltdc = {&ltdc};
TIM_HandleTypeDef htim3 = {.Instance = &sim_tim3};
volatile uint16_t adc_values[ADC_NB_CHANNELS];
volatile uint8_t button_pressed = 0;
volatile uint32_t uwTick = 0;

static SDL_mutex *irq_lock;
static volatile uint32_t ltdc_address;
static volatile bool key_a, key_b, key_start;
static volatile bool asleep = false, restart = false, quit = false;
static const char *save_path = "gamegirl-save.bin";

void __disable_irq(void) { SDL_LockMutex(irq_lock); }
void __enable_irq(void)  { SDL_UnlockMutex(irq_lock); }

/* Les boucles d'attente actives du firmware ne doivent pas occuper un cœur entier */
static void yield_in_loops(void)
{
    static _Thread_local uint32_t last, calls;
    if (uwTick != last)
    {
        last = uwTick;
        calls = 0;
    }
    else if (++calls > 100)
        SDL_Delay(1);
}

uint32_t HAL_GetTick(void)
{
    yield_in_loops();
    return uwTick;
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    yield_in_loops();
    if (port == GPIOA && pin == GPIO_PIN_0) return key_a ? GPIO_PIN_SET : GPIO_PIN_RESET;
    if (port == GPIOE && pin == GPIO_PIN_2) return key_b ? GPIO_PIN_SET : GPIO_PIN_RESET;
    if (port == GPIOE && pin == GPIO_PIN_4) return key_start ? GPIO_PIN_SET : GPIO_PIN_RESET;
    return GPIO_PIN_RESET;
}

void sim_ltdc_address(uint32_t addr) { ltdc_address = addr; }

/* storage.c ne garde que 32 bits d'adresse : l'écart au début du secteur suffit */
HAL_StatusTypeDef HAL_FLASH_Program(uint32_t type, uint32_t addr, uint64_t value)
{
    (void)type;
    uint32_t i = (addr - (uint32_t)SECTOR_ADDR) / 4;
    if (i >= FLASH_WORDS)
        return HAL_ERROR;
    sim_flash[i] &= (uint32_t)value;   /* comme la vraie flash : des 1 vers 0 seulement */
    return HAL_OK;
}

HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *erase, uint32_t *err)
{
    (void)erase;
    (void)err;
    memset(sim_flash, 0xFF, sizeof sim_flash);
    return HAL_OK;
}

void HAL_FLASH_Lock(void)
{
    FILE *f = fopen(save_path, "wb");
    if (f == NULL || fwrite(sim_flash, sizeof sim_flash, 1, f) != 1)
        fprintf(stderr, "sauvegarde impossible : %s\n", save_path);
    if (f != NULL)
        fclose(f);
}

void HAL_PWR_EnterSTANDBYMode(void)
{
    asleep = true;
    SDL_Delay(1000);
}

/* Sur la console, le bootloader d'usine prend la main ; ici on redémarre */
void update_reboot(void)
{
    printf("[sim] redemarrage en mode mise a jour (bootloader)\n");
    restart = true;
    while (1)
        SDL_Delay(1000);
}

/* ---- Threads ----------------------------------------------------------------- */

static int systick_thread(void *arg)
{
    (void)arg;
    uint64_t start = SDL_GetTicks64();
    uint64_t done = 0;
    while (!quit)
    {
        uint64_t now = SDL_GetTicks64() - start;
        if (now - done > 100)   /* ordinateur en veille ou figé : ne pas rattraper */
            done = now - 1;
        for (; done < now; done++)
        {
            __disable_irq();
            HAL_IncTick();
            __enable_irq();
        }
        SDL_Delay(1);
    }
    return 0;
}

/* Même déroulé que main() dans Src/main.c, sans l'init des périphériques */
static int firmware_thread(void *arg)
{
    (void)arg;
    backlight_init();
    buzzer_init();
    game_exit_init();
    easy_init();
    link_init();
    buzzer_play(SND_BOOT);
    display_init();
    power_init();
    print_menu();
    while (1)
    {
        if (button_pressed)
        {
            button_pressed = 0;
            buzzer_play(SND_SELECT);
            start_game();
            print_menu();
        }
        if (new_selection())
        {
            menu_move(selection_joy());
            buzzer_play(SND_MOVE);
            print_menu();
        }
        menu_tick();
        remote_poll(true);
        HAL_Delay(100);
    }
    return 0;
}

static void audio_callback(void *arg, Uint8 *stream, int len)
{
    (void)arg;
    static double phase = 0;
    int16_t *out = (int16_t *)stream;
    double period = sim_tim12.ARR + 1.0;
    double duty = sim_tim12.CCR1 / period;
    int16_t amp = (int16_t)(5000 * sin(M_PI * (duty > 0.5 ? 0.5 : duty)));

    for (int i = 0; i < len / 2; i++)
    {
        phase += 1e6 / period / AUDIO_HZ;
        phase -= floor(phase);
        out[i] = (amp == 0) ? 0 : (phase < 0.5 ? amp : -amp);
    }
}

/* ---- Commandes --------------------------------------------------------------- */

static uint16_t battery_sim_mv = 4000;
static bool usb = false;

static void set_battery(void)
{
    uint32_t mv = usb ? 4700 : battery_sim_mv;
    adc_values[ADC_IDX_VREFINT] = VREFINT_CAL;
    adc_values[ADC_IDX_VBAT] = (uint16_t)(mv / 2 * 4095 / 3300);
}

/* right et up sur -1..1 */
static void set_stick(double right, double up)
{
    adc_values[ADC_IDX_JOY_Y] = (uint16_t)(2048 - right * 2047);   /* axe câblé à l'envers */
    adc_values[ADC_IDX_JOY_X] = (uint16_t)(2048 + up * 2047);
}

static void set_a(bool down)
{
    if (down && !key_a)
    {
        if (asleep)
            restart = true;
        button_pressed = 1;
    }
    key_a = down;
}

static void set_start(bool down)
{
    if (down && !key_start)
        game_exit_request();
    key_start = down;
}

/* Reçoit une ligne comme si l'ESP32 l'envoyait sur l'UART */
static void link_inject(const char *text)
{
    printf("[sim] -> %s\n", text);
    for (const char *p = text; *p; p++)
        link_rx_byte((uint8_t)*p);
    link_rx_byte('\n');
}

static void nfc_card(const char *name)
{
    char line[32];
    snprintf(line, sizeof line, "@NFC %s", name);
    link_inject(line);
}

static void key_down(SDL_Keycode key)
{
    static const char *const cards[10] = {"FILOU", "SNAKE", "PONG", "2048", "PUISSANCE4",
                                          "ROCKET", "TETRIS", "FLAPPY", "BRIQUES", "PACMAN"};
    if (key >= SDLK_F1 && key <= SDLK_F10)
        nfc_card(cards[(key - SDLK_F1 + 1) % 10]);
    else if (key == SDLK_u)
        usb = !usb;
    else if (key == SDLK_p && battery_sim_mv > 3300)
        battery_sim_mv -= 50;
    else if (key == SDLK_o && battery_sim_mv < 4200)
        battery_sim_mv += 50;
    set_battery();
}

static void read_keyboard(SDL_GameController *pad)
{
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    double x = k[SDL_SCANCODE_RIGHT] - k[SDL_SCANCODE_LEFT];
    double y = k[SDL_SCANCODE_UP] - k[SDL_SCANCODE_DOWN];
    bool a = k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_RETURN];
    bool b = k[SDL_SCANCODE_B];
    bool start = k[SDL_SCANCODE_ESCAPE];

    if (pad != NULL)
    {
        double px = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 32768.0;
        double py = -SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 32768.0;
        if (fabs(px) > 0.1 || fabs(py) > 0.1)
        {
            x = px;
            y = py;
        }
        a |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A);
        b |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B);
        start |= SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
    }
    set_stick(x, y);
    set_a(a);
    key_b = b;
    set_start(start);
}

/* ---- Image ------------------------------------------------------------------- */

static uint16_t screen[LCD_H * LCD_W];

/* Fin de trame : prend le framebuffer choisi par display_swap() */
static void vblank(void)
{
    if (ltdc.SRCR & LTDC_SRCR_VBR)
    {
        const uint16_t *fb = (const uint16_t *)((const uint8_t *)sim_sdram +
                                                (ltdc_address - (uint32_t)SDRAM_ADDR_1));
        for (uint32_t i = 0; i < LCD_W * LCD_H; i++)
            screen[i] = fb[DISPLAY_ROTATE_180 ? LCD_W * LCD_H - 1 - i : i];
        ltdc.SRCR = 0;
    }
}

static bool save_screen(const char *path)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(screen, LCD_W, LCD_H, 16, LCD_W * 2,
                                                        SDL_PIXELFORMAT_RGB565);
    SDL_Surface *rgb = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_RGB24, 0);
    bool ok = SDL_SaveBMP(rgb, path) == 0;
    SDL_FreeSurface(rgb);
    SDL_FreeSurface(s);
    return ok;
}

/* ---- Script (essais automatiques) -------------------------------------------- */

/* Une étape par argument ; renvoie false à la fin. Une touche est tenue 120 ms
 * puis relâchée 250 ms (au-delà de l'anti-rebond du joystick). */
static bool script_step(char **argv, int argc)
{
    static int i = 0;
    static uint64_t until = 0, release_at = 0;
    uint64_t now = SDL_GetTicks64();

    if (release_at != 0 && now >= release_at)
    {
        set_stick(0, 0);
        set_a(false);
        key_b = false;
        set_start(false);
        release_at = 0;
    }
    if (now < until)
        return true;
    if (i >= argc)
        return false;

    const char *s = argv[i++];
    until = now + 370;
    release_at = now + 120;
    if (!strcmp(s, "right"))      set_stick(1, 0);
    else if (!strcmp(s, "left"))  set_stick(-1, 0);
    else if (!strcmp(s, "up"))    set_stick(0, 1);
    else if (!strcmp(s, "down"))  set_stick(0, -1);
    else if (!strcmp(s, "a"))     set_a(true);
    else if (!strcmp(s, "start")) set_start(true);
    else if (!strncmp(s, "b:", 2))
    {
        key_b = true;
        release_at = now + (uint64_t)atoi(s + 2);
        until = release_at + 100;
    }
    else if (!strncmp(s, "wait:", 5)) until = now + (uint64_t)atoi(s + 5);
    else if (!strncmp(s, "nfc:", 4))  nfc_card(s + 4);
    else if (s[0] == '@')             link_inject(s);
    else if (!strncmp(s, "mv:", 3))
    {
        battery_sim_mv = (uint16_t)atoi(s + 3);
        set_battery();
    }
    else if (!strncmp(s, "shot:", 5))
    {
        if (!save_screen(s + 5))
            fprintf(stderr, "capture impossible : %s\n", s + 5);
        until = now;
    }
    else
    {
        fprintf(stderr, "etape inconnue : %s\n", s);
        exit(2);
    }
    return true;
}

static void usage(void)
{
    puts("GameGirl - simulateur\n"
         "  fleches          joystick\n"
         "  espace / entree  bouton A\n"
         "  B                bouton B\n"
         "  echap            START (retour au menu)\n"
         "  F1..F10          pose une carte NFC : Snake, Pong, 2048, Puissance4, Rocket,\n"
         "                   Tetris, Flappy, Briques, Pacman, Filou\n"
         "  O / P            batterie + / -       U  brancher l'USB\n"
         "Une manette est aussi reconnue.\n");
}

int main(int argc, char **argv)
{
    bool script = argc > 1 && !strcmp(argv[1], "--script");
    if (argc > 1 && !script)
    {
        usage();
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (getenv("SIM_SAVE") != NULL)
        save_path = getenv("SIM_SAVE");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0)
    {
        fprintf(stderr, "SDL : %s\n", SDL_GetError());
        return 1;
    }
    usage();

    memset(sim_flash, 0xFF, sizeof sim_flash);
    FILE *f = fopen(save_path, "rb");
    if (f != NULL)
    {
        if (fread(sim_flash, sizeof sim_flash, 1, f) != 1)
            memset(sim_flash, 0xFF, sizeof sim_flash);
        fclose(f);
    }
    set_battery();
    set_stick(0, 0);

    SDL_Window *win = SDL_CreateWindow("GameGirl", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       LCD_W * SCALE, LCD_H * SCALE,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    SDL_Texture *tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565,
                                               SDL_TEXTUREACCESS_STREAMING, LCD_W, LCD_H) : NULL;
    if (tex == NULL)
    {
        fprintf(stderr, "SDL : %s\n", SDL_GetError());
        return 1;
    }
    SDL_RenderSetLogicalSize(ren, LCD_W, LCD_H);

    SDL_AudioSpec want = {.freq = AUDIO_HZ, .format = AUDIO_S16SYS, .channels = 1,
                          .samples = 512, .callback = audio_callback};
    SDL_AudioDeviceID audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (audio != 0)
        SDL_PauseAudioDevice(audio, 0);

    SDL_GameController *pad = NULL;
    irq_lock = SDL_CreateMutex();
    SDL_CreateThread(systick_thread, "systick", NULL);
    SDL_CreateThreadWithStackSize(firmware_thread, "firmware", 4 << 20, NULL);

    double next_frame = SDL_GetTicks64();
    while (!quit && !restart)
    {
        SDL_Event e;
        while (SDL_PollEvent(&e))
        {
            if (e.type == SDL_QUIT)
                quit = true;
            else if (e.type == SDL_KEYDOWN && !e.key.repeat)
                key_down(e.key.keysym.sym);
            else if (e.type == SDL_CONTROLLERDEVICEADDED && pad == NULL)
                pad = SDL_GameControllerOpen(e.cdevice.which);
            else if (e.type == SDL_CONTROLLERDEVICEREMOVED && pad != NULL)
            {
                SDL_GameControllerClose(pad);
                pad = NULL;
            }
        }
        if (!script)
            read_keyboard(pad);
        else if (!script_step(argv + 2, argc - 2))
            quit = true;

        vblank();
        /* Rétroéclairage : gamma pour que 10 % reste visible, comme à l'œil */
        double light = pow((double)sim_tim3.CCR1 / (sim_tim3.ARR + 1), 0.45);
        Uint8 level = asleep ? 0 : (Uint8)(255 * fmin(light, 1));
        SDL_UpdateTexture(tex, NULL, screen, LCD_W * 2);
        SDL_SetTextureColorMod(tex, level, level, level);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);

        next_frame += FRAME_MS;
        double now = SDL_GetTicks64();
        if (next_frame > now)
            SDL_Delay((Uint32)(next_frame - now));
        else
            next_frame = now;
    }

    fflush(stdout);
    if (restart && !script)
    {
        SDL_Quit();
        execv(argv[0], argv);
        perror("redemarrage");
    }
    _exit(0);   /* les threads du firmware ne se terminent jamais */
}
