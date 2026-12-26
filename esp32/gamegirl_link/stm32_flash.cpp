#include "stm32_flash.h"

static const uint8_t ACK = 0x79, NACK = 0x1F;
static const uint32_t FLASH_START = 0x08000000;
static const size_t CHUNK = 256;

struct Chip {
  uint16_t id;
  size_t max_size;            // s'arrête avant le secteur des sauvegardes
  uint32_t ram_start, ram_end;
  size_t align;
  uint16_t sector_kb[11];
};
static const Chip CHIPS[] = {
  {0x419, 896 * 1024, 0x20000000, 0x20030000, 4, {16, 16, 16, 16, 64, 128, 128, 128, 128, 128, 128}},   // STM32F42x (v1)
  {0x450, 1024 * 1024, 0x24000000, 0x24080000, 32, {128, 128, 128, 128, 128, 128, 128, 128}},          // STM32H743 (v2)
};

static HardwareSerial *port;

static bool wait_ack(uint32_t timeout) {
  port->setTimeout(timeout);
  uint8_t reply;
  return port->readBytes(&reply, 1) == 1 && reply == ACK;
}

static bool command(uint8_t code) {
  const uint8_t bytes[] = {code, (uint8_t)(code ^ 0xFF)};
  port->write(bytes, 2);
  return wait_ack(1000);
}

static bool send_checked(const uint8_t *bytes, size_t length, uint32_t timeout) {
  uint8_t sum = 0;
  for (size_t i = 0; i < length; i++) sum ^= bytes[i];
  port->write(bytes, length);
  port->write(sum);
  return wait_ack(timeout);
}

static bool address(uint32_t addr) {
  const uint8_t bytes[] = {(uint8_t)(addr >> 24), (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr};
  return send_checked(bytes, 4, 1000);
}

static bool sync_bootloader() {
  port->setTimeout(500);
  for (int i = 0; i < 10; i++) {
    while (port->available()) port->read();
    port->write((uint8_t)0x7F);
    uint8_t reply;
    if (port->readBytes(&reply, 1) == 1 && (reply == ACK || reply == NACK)) return true;
  }
  return false;
}

static bool read_chip_id(uint16_t &id) {
  uint8_t bytes[3];
  if (!command(0x02) || port->readBytes(bytes, 3) != 3 || !wait_ack(1000)) return false;
  id = bytes[1] << 8 | bytes[2];
  return true;
}

// La pile du firmware est en RAM : son adresse dit pour quelle puce il est compilé
static const Chip *chip_of(uint32_t stack) {
  for (const Chip &chip : CHIPS)
    if (stack > chip.ram_start && stack <= chip.ram_end) return &chip;
  return nullptr;
}

static bool erase(const Chip &chip, size_t size) {
  uint8_t bytes[2 + 2 * 11] = {0};
  uint8_t count = 0;
  for (size_t end = 0; end < size; count++) {
    end += chip.sector_kb[count] * 1024UL;
    bytes[2 + 2 * count + 1] = count;
  }
  bytes[1] = count - 1;
  return command(0x44) && send_checked(bytes, 2 + 2 * count, 60000);
}

static bool write_block(uint32_t addr, const uint8_t *data, size_t length, size_t align) {
  uint8_t bytes[1 + CHUNK];
  size_t padded = (length + align - 1) & ~(align - 1);
  memset(bytes, 0xFF, sizeof bytes);
  bytes[0] = padded - 1;
  memcpy(bytes + 1, data, length);
  return command(0x31) && address(addr) && send_checked(bytes, 1 + padded, 3000);
}

static bool read_block(uint32_t addr, uint8_t *data, size_t length) {
  if (!command(0x11) || !address(addr)) return false;
  const uint8_t bytes[] = {(uint8_t)(length - 1), (uint8_t)((length - 1) ^ 0xFF)};
  port->write(bytes, 2);
  return wait_ack(1000) && port->readBytes(data, length) == length;
}

const char *stm32_check_image(File &image) {
  uint32_t vectors[2];
  image.seek(0);
  if (image.size() < 1024) return "Fichier trop petit.";
  if (image.read((uint8_t *)vectors, sizeof vectors) != sizeof vectors) return "Fichier illisible.";
  const Chip *chip = chip_of(vectors[0]);
  bool entry_ok = vectors[1] >= FLASH_START && vectors[1] < FLASH_START + image.size() && (vectors[1] & 1);
  if (!chip || !entry_ok) return "Ce n'est pas un firmware GameGirl.";
  return image.size() > chip->max_size ? "Fichier trop gros." : nullptr;
}

const char *stm32_flash(HardwareSerial &uart, File &image, void (*progress)(const char *step, int percent)) {
  uint8_t data[CHUNK], back[CHUNK];
  size_t size = image.size();
  port = &uart;

  const char *problem = stm32_check_image(image);
  if (problem) return problem;
  if (!sync_bootloader()) return "La console ne répond pas.";
  uint32_t stack;
  uint16_t id;
  image.seek(0);
  if (image.read((uint8_t *)&stack, sizeof stack) != sizeof stack) return "Fichier illisible.";
  const Chip &chip = *chip_of(stack);
  if (!read_chip_id(id)) return "Identification refusée.";
  if (id != chip.id) return "Ce firmware est pour une autre puce.";
  progress("Effacement", 0);
  if (!erase(chip, size)) return "Effacement refusé.";

  for (int verify = 0; verify <= 1; verify++) {
    image.seek(0);
    for (size_t at = 0; at < size;) {
      size_t length = image.read(data, min(CHUNK, size - at));
      if (length == 0) return "Lecture du fichier impossible.";
      if (!verify && !write_block(FLASH_START + at, data, length, chip.align)) return "Écriture refusée.";
      if (verify && (!read_block(FLASH_START + at, back, length) || memcmp(data, back, length) != 0))
        return "Relecture différente.";
      at += length;
      progress(verify ? "Vérification" : "Écriture", at * 100 / size);
      yield();
    }
  }
  if (!command(0x21) || !address(FLASH_START)) return "Démarrage refusé : éteindre et rallumer.";
  return nullptr;
}
