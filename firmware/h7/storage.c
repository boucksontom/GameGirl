#include <stdbool.h>
#include "main.h"
#include "storage.h"

/* Même journal que Engine/Src/storage.c, pour la flash du STM32H743 : elle
 * s'écrit par blocs de 32 octets, une seule fois entre deux effacements. Chaque
 * enregistrement occupe donc un bloc. Dernier secteur de la banque 2 : le
 * programme (banque 1) continue de tourner pendant l'écriture. */

#define SECTOR_ADDR 0x081E0000UL
#define MAGIC       0x47473748UL   /* "GG7H" */

typedef struct {
    uint32_t magic;
    uint32_t key;
    uint32_t value;
    uint32_t check;       /* ~(key ^ value) : écarte un bloc coupé en pleine écriture */
    uint32_t unused[4];
} record_t;

#define RECORDS    ((volatile record_t *)SECTOR_ADDR)
#define NB_RECORDS (128UL * 1024UL / sizeof(record_t))

static uint32_t cache[STORAGE_NB_KEYS];
static uint32_t next = 0;
static bool ready = false;

static void append(uint32_t key, uint32_t value)
{
    record_t record __attribute__((aligned(32))) = {MAGIC, key, value, ~(key ^ value), {0}};
    HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, (uint32_t)&RECORDS[next++], (uint32_t)&record);
}

/* Efface le secteur et réécrit le cache (~1 à 2 s) */
static void rewrite(void)
{
    FLASH_EraseInitTypeDef erase = {
        .TypeErase    = FLASH_TYPEERASE_SECTORS,
        .Banks        = FLASH_BANK_2,
        .Sector       = FLASH_SECTOR_7,
        .NbSectors    = 1,
        .VoltageRange = FLASH_VOLTAGE_RANGE_3,
    };
    uint32_t error;

    next = 0;
    HAL_FLASH_Unlock();
    if (HAL_FLASHEx_Erase(&erase, &error) == HAL_OK)
        for (uint32_t k = 0; k < STORAGE_NB_KEYS; k++)
            if (cache[k] != STORAGE_EMPTY)
                append(k, cache[k]);
    HAL_FLASH_Lock();
}

static void load(void)
{
    ready = true;
    for (uint32_t k = 0; k < STORAGE_NB_KEYS; k++)
        cache[k] = STORAGE_EMPTY;

    bool damaged = false;
    for (next = 0; next < NB_RECORDS; next++)
    {
        uint32_t magic = RECORDS[next].magic, key = RECORDS[next].key;
        uint32_t value = RECORDS[next].value, sum = RECORDS[next].check;
        if (magic == 0xFFFFFFFFUL && key == 0xFFFFFFFFUL && value == 0xFFFFFFFFUL && sum == 0xFFFFFFFFUL)
            break;
        if (magic != MAGIC || sum != ~(key ^ value))
            damaged = true;
        else if (key < STORAGE_NB_KEYS)
            cache[key] = value;
    }
    if (damaged)
        rewrite();
}

uint32_t storage_get(storage_key_t key)
{
    if (!ready)
        load();
    return (key < STORAGE_NB_KEYS) ? cache[key] : STORAGE_EMPTY;
}

void storage_set(storage_key_t key, uint32_t value)
{
    if (!ready)
        load();
    if (key >= STORAGE_NB_KEYS || cache[key] == value)
        return;

    cache[key] = value;
    if (next >= NB_RECORDS)
    {
        rewrite();
        return;
    }
    HAL_FLASH_Unlock();
    append(key, value);
    HAL_FLASH_Lock();
}
