#pragma once

// Page servie par la console. %SCORES% est remplacé à l'envoi.
static const char PAGE[] = R"html(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>GameGirl</title>
<script>try { document.documentElement.dataset.theme = localStorage.getItem('theme') || 'auto'; } catch { document.documentElement.dataset.theme = 'auto'; }</script>
<style>
:root { color-scheme: light; --bg: #fff; --fg: #1c1b22; --border: #85828f; --accent: #8a2196; }
[data-theme="dark"] { color-scheme: dark; --bg: #16151a; --fg: #f1eff5; --border: #7d7a88; --accent: #e08ae9; }
@media (prefers-color-scheme: dark) { [data-theme="auto"] { color-scheme: dark; --bg: #16151a; --fg: #f1eff5; --border: #7d7a88; --accent: #e08ae9; } }
body { margin: 0 auto; max-width: 32rem; padding: 1rem; background: var(--bg); color: var(--fg); font: 1rem/1.5 system-ui, sans-serif; }
td, th { padding: .25rem 1rem .25rem 0; text-align: left; }
label { display: block; margin-top: 1rem; }
input, select, button { font: inherit; color: inherit; max-width: 100%; }
select, button { padding: .5rem 1rem; border: 1px solid var(--border); border-radius: .4rem; background: var(--bg); }
:focus-visible { outline: 3px solid var(--accent); outline-offset: 2px; }
</style>
</head>
<body>
<main>
<h1>GameGirl</h1>
<h2>Records</h2>
<table>%SCORES%</table>
<h2>Mise à jour</h2>
<form id="form">
<label for="file">Firmware (GameGirl.bin)</label>
<input type="file" id="file" accept=".bin" required>
<p><button>Mettre à jour</button></p>
</form>
<p id="status" role="status"></p>
<label for="theme">Thème</label>
<select id="theme"><option value="auto">Auto</option><option value="light">Clair</option><option value="dark">Sombre</option></select>
</main>
<script>
const $ = (id) => document.getElementById(id);
const show = (text) => { $('status').textContent = text; };
const poll = async () => {
  try {
    const text = await (await fetch('/status')).text();
    show(text);
    if (text.startsWith('Terminé') || text.startsWith('Erreur')) return;
  } catch { /* Wi-Fi coupé un instant : on réessaie */ }
  setTimeout(poll, 1000);
};
$('form').addEventListener('submit', async (e) => {
  e.preventDefault();
  const body = new FormData();
  body.append('firmware', $('file').files[0]);
  show('Envoi du fichier…');
  try {
    const reply = await fetch('/update', { method: 'POST', body });
    if (reply.ok) poll();
    else show(await reply.text());
  } catch { show('Erreur : envoi interrompu.'); }
});
$('theme').value = document.documentElement.dataset.theme;
$('theme').addEventListener('change', () => {
  document.documentElement.dataset.theme = $('theme').value;
  try { localStorage.setItem('theme', $('theme').value); } catch {}
});
</script>
</body>
</html>)html";
