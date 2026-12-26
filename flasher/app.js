(() => {
  const { Bootloader, checkImage } = globalThis.GameGirlFlash;
  const $ = (id) => document.getElementById(id);
  const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  let image = null;
  let busy = false;

  // Accès en octets au port série, avec délai d'attente
  class Port {
    constructor(serial) {
      this.serial = serial;
    }

    async open(parity) {
      await this.serial.open({ baudRate: 115200, parity, bufferSize: 4096 });
      this.buffer = [];
      this.wake = () => {};
      this.reader = this.serial.readable.getReader();
      this.writer = this.serial.writable.getWriter();
      this.pump = this.receive();
    }

    async receive() {
      try {
        for (;;) {
          const { value, done } = await this.reader.read();
          if (done) return;
          for (const byte of value) this.buffer.push(byte);
          this.wake();
        }
      } catch {
        // port débranché : les lectures en attente expirent d'elles-mêmes
      }
    }

    async close() {
      await this.reader.cancel().catch(() => {});
      await this.pump;
      this.reader.releaseLock();
      this.writer.releaseLock();
      await this.serial.close().catch(() => {});
    }

    write(bytes) {
      return this.writer.write(Uint8Array.from(bytes));
    }

    async read(count, timeout) {
      const end = performance.now() + timeout;
      while (this.buffer.length < count) {
        const left = end - performance.now();
        if (left <= 0) throw new Error('La console ne répond plus.');
        await new Promise((resolve) => {
          this.wake = resolve;
          setTimeout(resolve, left);
        });
      }
      return this.buffer.splice(0, count);
    }

    async waitText(pattern, timeout) {
      const end = performance.now() + timeout;
      while (performance.now() < end) {
        const match = String.fromCharCode(...this.buffer).match(pattern);
        if (match) return match[0];
        await sleep(50);
      }
      return null;
    }
  }

  const show = (text, error = false) => {
    $('status').textContent = text;
    $('status').classList.toggle('error', error);
  };

  const refresh = () => { $('start').disabled = busy || !image || !navigator.serial; };

  // Passe la console en mode mise à jour. Sans réponse, on continue quand même :
  // elle y est peut-être déjà (Réglages > Mise à jour, ou envoi interrompu).
  const enterUpdateMode = async (port) => {
    await port.open('none');
    try {
      await port.write(new TextEncoder().encode('\n@UPDATE\n'));
      let reply = await port.waitText(/@OK UPDATE|@ERR BATTERY/, 1500);
      if (reply === '@ERR BATTERY') throw new Error('Batterie trop faible : brancher le chargeur.');
      if (!reply) {
        await port.write(new TextEncoder().encode('\n@BOOT\n')); // ESP32 : passe par BOOT0 et NRST
        reply = await port.waitText(/@OK UPDATE/, 1500);
      }
      if (reply) await sleep(4000); // consignes à l'écran, puis redémarrage
    } finally {
      await port.close();
    }
  };

  const update = async () => {
    const port = new Port(await navigator.serial.requestPort());
    show('Connexion à la console…');
    await enterUpdateMode(port);
    await port.open('even');
    try {
      await new Bootloader(port).flash(image, (step, ratio) => {
        $('progress').value = ratio;
        show(`${step}… ${Math.round(ratio * 100)} %`);
      });
    } finally {
      await port.close();
    }
  };

  $('file').addEventListener('change', async () => {
    const [file] = $('file').files;
    image = file ? new Uint8Array(await file.arrayBuffer()) : null;
    const problem = image && checkImage(image);
    if (problem) image = null;
    show(problem || '', Boolean(problem));
    refresh();
  });

  $('start').addEventListener('click', async () => {
    busy = true;
    refresh();
    $('progress').value = 0;
    $('progress').hidden = false;
    try {
      await update();
      show('Terminé : la console redémarre.');
    } catch (e) {
      if (e.name === 'NotFoundError') show('Aucun port choisi.');
      else show(`${e.message} Laisser la console allumée et réessayer.`, true);
    }
    busy = false;
    refresh();
  });

  window.addEventListener('beforeunload', (e) => { if (busy) e.preventDefault(); });

  $('theme').value = document.documentElement.dataset.theme;
  $('theme').addEventListener('change', () => {
    document.documentElement.dataset.theme = $('theme').value;
    try { localStorage.setItem('theme', $('theme').value); } catch {}
  });

  if (!navigator.serial) show('Ce navigateur ne gère pas le port série : utiliser Chrome ou Edge sur ordinateur.', true);
})();
