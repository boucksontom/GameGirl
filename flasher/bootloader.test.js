// node --test flasher/
const test = require('node:test');
const assert = require('node:assert');
require('./bootloader.js');

const { Bootloader, CHIPS, checkImage, sectorsFor } = globalThis.GameGirlFlash;
const FLASH = 0x08000000;

// Imite la ROM : vérifie les sommes de contrôle et le comportement de la flash
class FakeChip {
  constructor({ id = 0x419, corruptAt = -1 } = {}) {
    const chip = CHIPS.find((candidate) => candidate.id === id) ?? CHIPS[0];
    this.starts = chip.sectors.reduce((starts, size) => [...starts, starts.at(-1) + size], [0]);
    this.align = chip.align;
    Object.assign(this, { id, corruptAt, out: [], state: 'sync', erased: [], started: false });
    this.flash = new Uint8Array(2048 * 1024).fill(0x55);
  }

  async read(count) {
    if (this.out.length < count) throw new Error('timeout');
    return this.out.splice(0, count);
  }

  async write(bytes) {
    const b = [...bytes];
    const sum = () => assert.strictEqual(b.reduce((x, y) => x ^ y, 0), 0, 'somme de contrôle');
    const { state } = this;
    if (state === 'sync') {
      assert.deepStrictEqual(b, [0x7F]);
      this.state = 'command';
    } else if (state === 'command') {
      assert.strictEqual(b[0] ^ b[1], 0xFF);
      if (b[0] === 0x02) {
        this.out.push(0x79, 1, this.id >> 8, this.id & 0xFF);
      } else {
        this.state = { 0x44: 'erase', 0x31: 'write', 0x11: 'read', 0x21: 'go' }[b[0]];
      }
    } else if (state === 'erase') {
      sum();
      assert.strictEqual(b.length, 2 + 2 * (b[1] + 1) + 1);
      for (let i = 2; i < b.length - 1; i += 2) {
        const s = b[i + 1];
        this.erased.push(s);
        this.flash.fill(0xFF, this.starts[s], this.starts[s + 1]);
      }
      this.state = 'command';
    } else if (['write', 'read', 'go'].includes(state)) {
      sum();
      this.addr = ((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) - FLASH;
      if (state === 'go') this.started = this.addr === 0;
      this.state = state === 'go' ? 'running' : `${state}-data`;
    } else if (state === 'write-data') {
      sum();
      assert.strictEqual(b.length, b[0] + 3);
      assert.strictEqual((b[0] + 1) % this.align, 0);
      assert.strictEqual(this.addr % this.align, 0);
      b.slice(1, -1).forEach((v, i) => {
        assert.strictEqual(this.flash[this.addr + i], 0xFF, 'écriture sans effacement');
        this.flash[this.addr + i] = this.addr + i === this.corruptAt ? v ^ 1 : v;
      });
      this.state = 'command';
    } else if (state === 'read-data') {
      assert.strictEqual(b[0] ^ b[1], 0xFF);
      this.out.push(0x79, ...this.flash.subarray(this.addr, this.addr + b[0] + 1));
      this.state = 'command';
      return;
    }
    this.out.push(0x79);
  }
}

const makeImage = (size, stack = 0x20030000) => {
  const image = Uint8Array.from({ length: size }, (_, i) => (i * 7 + (i >> 8)) & 0xFF);
  new DataView(image.buffer).setUint32(0, stack, true);
  new DataView(image.buffer).setUint32(4, FLASH + 0x201, true);
  return image;
};

test('écrit, vérifie et démarre sans toucher aux sauvegardes', async () => {
  const chip = new FakeChip();
  const image = makeImage(285093);
  await new Bootloader(chip).flash(image);
  assert.deepStrictEqual(chip.flash.subarray(0, image.length), image);
  assert.deepStrictEqual(chip.erased, [0, 1, 2, 3, 4, 5, 6]);
  assert.ok(chip.flash.subarray(896 * 1024).every((v) => v === 0x55));
  assert.ok(chip.started);
});

test('la plus grosse image n\'efface jamais le secteur 11', () => {
  assert.strictEqual(sectorsFor(896 * 1024), 11);
  assert.strictEqual(sectorsFor(16 * 1024), 1);
  assert.strictEqual(sectorsFor(16 * 1024 + 1), 2);
  assert.match(checkImage(makeImage(896 * 1024 + 4)), /trop gros/);
});

test('refuse un fichier qui n\'est pas un firmware', async () => {
  const chip = new FakeChip();
  await assert.rejects(new Bootloader(chip).flash(new Uint8Array(5000)), /firmware/);
  assert.deepStrictEqual(chip.erased, []);
});

test('refuse une autre puce avant d\'effacer', async () => {
  const chip = new FakeChip({ id: 0x413 });
  await assert.rejects(new Bootloader(chip).flash(makeImage(5000)), /Puce inattendue/);
  assert.deepStrictEqual(chip.erased, []);
});

test('détecte une écriture corrompue et ne démarre pas', async () => {
  const chip = new FakeChip({ corruptAt: 3000 });
  await assert.rejects(new Bootloader(chip).flash(makeImage(5000)), /Relecture différente/);
  assert.ok(!chip.started);
});

test('écrit un firmware H743 par blocs de 32 octets', async () => {
  const chip = new FakeChip({ id: 0x450 });
  const image = makeImage(299860, 0x24080000);
  await new Bootloader(chip).flash(image);
  assert.deepStrictEqual(chip.flash.subarray(0, image.length), image);
  assert.deepStrictEqual(chip.erased, [0, 1, 2]);
  assert.ok(chip.started);
});

test('refuse le firmware de l\'autre puce avant d\'effacer', async () => {
  for (const [id, stack] of [[0x450, 0x20030000], [0x419, 0x24080000]]) {
    const chip = new FakeChip({ id });
    await assert.rejects(new Bootloader(chip).flash(makeImage(5000, stack)), /Ce firmware est pour/);
    assert.deepStrictEqual(chip.erased, []);
  }
});
