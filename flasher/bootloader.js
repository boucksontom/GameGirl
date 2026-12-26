// Protocole du bootloader d'usine STM32 sur UART (ST AN3155), pour le STM32F42x (v1) et le STM32H743 (v2).
// `port` fournit write(bytes) et read(count, timeoutMs), qui rejette si le délai expire.
(() => {
  const ACK = 0x79;
  const NACK = 0x1F;
  const FLASH = 0x08000000;
  const KB = 1024;
  // maxSize s'arrête avant le secteur des sauvegardes ; ram = bornes du pointeur de pile
  const CHIPS = [
    { id: 0x419, name: 'STM32F429', maxSize: 896 * KB, sectors: [16, 16, 16, 16, 64, 128, 128, 128, 128, 128, 128].map((kb) => kb * KB), ram: [0x20000000, 0x20030000], align: 4 },
    { id: 0x450, name: 'STM32H743', maxSize: 1024 * KB, sectors: Array(8).fill(128 * KB), ram: [0x24000000, 0x24080000], align: 32 },
  ];
  const CHUNK = 256;

  const xor = (bytes, seed = 0) => bytes.reduce((a, b) => a ^ b, seed);

  const sectorsFor = (size, chip = CHIPS[0]) => {
    let count = 0;
    for (let end = 0; end < size; count++) end += chip.sectors[count];
    return count;
  };

  // La pile du firmware est en RAM : son adresse dit pour quelle puce il est compilé
  const chipOf = (image) => {
    if (image.length < 8) return undefined;
    const stack = new DataView(image.buffer, image.byteOffset, image.byteLength).getUint32(0, true);
    return CHIPS.find(({ ram }) => stack > ram[0] && stack <= ram[1]);
  };

  // Renvoie un message d'erreur, ou null si le fichier ressemble au firmware
  const checkImage = (image) => {
    if (image.length < 1024) return 'Fichier trop petit.';
    const chip = chipOf(image);
    const entry = new DataView(image.buffer, image.byteOffset, image.byteLength).getUint32(4, true);
    if (!chip || entry < FLASH || entry >= FLASH + image.length || !(entry & 1)) {
      return 'Ce n\'est pas un firmware GameGirl (.bin attendu, pas .hex ni .elf).';
    }
    if (image.length > chip.maxSize) return 'Fichier trop gros : il écraserait les sauvegardes.';
    return null;
  };

  class Bootloader {
    constructor(port) {
      this.port = port;
    }

    async ack(step, timeout = 1000) {
      const [reply] = await this.port.read(1, timeout);
      if (reply !== ACK) throw new Error(`${step} : refusé par la console (0x${reply.toString(16)})`);
    }

    async command(code, step) {
      await this.port.write([code, code ^ 0xFF]);
      await this.ack(step);
    }

    async address(addr, step) {
      const bytes = [addr >>> 24, (addr >>> 16) & 0xFF, (addr >>> 8) & 0xFF, addr & 0xFF];
      await this.port.write([...bytes, xor(bytes)]);
      await this.ack(step);
    }

    async sync(attempts = 10) {
      for (let i = 0; i < attempts; i++) {
        await this.port.write([0x7F]);
        try {
          const [reply] = await this.port.read(1, 500);
          // NACK : le bootloader était déjà synchronisé
          if (reply === ACK || reply === NACK) return;
        } catch (e) {
          if (i === attempts - 1) throw new Error('La console ne répond pas en mode mise à jour.', { cause: e });
        }
      }
      throw new Error('Réponse incompréhensible : vérifier le câblage de J4.');
    }

    async checkChip(expected) {
      await this.command(0x02, 'Identification');
      const [, high, low] = await this.port.read(3, 1000);
      await this.ack('Identification');
      const id = (high << 8) | low;
      const chip = CHIPS.find((candidate) => candidate.id === id);
      if (!chip) throw new Error(`Puce inattendue (0x${id.toString(16)}).`);
      if (chip !== expected) throw new Error(`Ce firmware est pour ${expected.name}, la console a un ${chip.name}.`);
    }

    async erase(count) {
      await this.command(0x44, 'Effacement');
      const bytes = [0, count - 1];
      for (let s = 0; s < count; s++) bytes.push(0, s);
      await this.port.write([...bytes, xor(bytes)]);
      await this.ack('Effacement', 60000);
    }

    async write(addr, data, align = 4) {
      const padded = [...data];
      while (padded.length % align) padded.push(0xFF);
      await this.command(0x31, 'Écriture');
      await this.address(addr, 'Écriture');
      const bytes = [padded.length - 1, ...padded];
      await this.port.write([...bytes, xor(bytes)]);
      await this.ack('Écriture', 3000);
    }

    async read(addr, length) {
      await this.command(0x11, 'Relecture');
      await this.address(addr, 'Relecture');
      await this.port.write([length - 1, (length - 1) ^ 0xFF]);
      await this.ack('Relecture');
      return this.port.read(length, 3000);
    }

    async go() {
      await this.command(0x21, 'Démarrage');
      await this.address(FLASH, 'Démarrage');
    }

    async flash(image, onProgress = () => {}) {
      const problem = checkImage(image);
      if (problem) throw new Error(problem);
      await this.sync();
      const chip = chipOf(image);
      await this.checkChip(chip);
      onProgress('Effacement', 0);
      await this.erase(sectorsFor(image.length, chip));
      for (const step of ['Écriture', 'Vérification']) {
        for (let at = 0; at < image.length; at += CHUNK) {
          const part = image.subarray(at, at + CHUNK);
          if (step === 'Écriture') await this.write(FLASH + at, part, chip.align);
          else {
            const back = await this.read(FLASH + at, part.length);
            if (part.some((byte, i) => byte !== back[i])) {
              throw new Error(`Relecture différente à 0x${(FLASH + at).toString(16)}.`);
            }
          }
          onProgress(step, Math.min(1, (at + CHUNK) / image.length));
        }
      }
      await this.go();
    }
  }

  globalThis.GameGirlFlash = { Bootloader, CHIPS, checkImage, sectorsFor };
})();
