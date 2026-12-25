// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import { bytesOf } from '../hostlink.js';
import { h, clear, download } from '../ui.js';
import { parseIni, readIni, applyChanges } from '../settingsini.js';

export const id = 'settings';
export const title = 'Settings';

export function init(root, app) {
  const body = h('div');
  const search = h('input', { type: 'search', placeholder: 'Search settings, help text, menu path', oninput: render });
  const count = h('span', { class: 'muted' });
  const applyBtn = h('button', { class: 'primary', disabled: true, onclick: apply }, 'Apply to radio');
  const revertBtn = h('button', { disabled: true, onclick: () => { changes.clear(); render(); } }, 'Revert');
  let sections = [];
  let loaded = false;
  const changes = new Map();   // 'section.key' -> new value

  root.append(h('h2', {}, 'Settings'),
    h('p', { class: 'muted' }, 'Read from /config/settings.ini on the radio, with the menu path, help and value names the radio writes there. Changes are written back and applied at once.'),
    h('div', { class: 'row' }, search,
      h('button', { onclick: load }, 'Reload from radio'),
      h('button', { onclick: () => app.run(async () => {
        download('settings.ini', await readIni(app.link), 'text/plain');
      }) }, 'Download'),
      applyBtn, revertBtn, count),
    body);

  async function load() {
    if (!app.link) return;
    await app.run(async () => {
      const text = await readIni(app.link);
      sections = parseIni(text);
      loaded = true;
      changes.clear();
      if (!sections.length) app.toast('The radio has no settings.ini yet: it writes one after the first change or save.', true);
      render();
    });
  }

  async function apply() {
    await app.run(async () => {
      const pairs = Object.fromEntries(changes);
      const r = await applyChanges(app.link, pairs);
      app.toast(`${r.applied} values applied` + (r.skipped ? `, ${r.skipped} lines skipped (line ${r.first})` : ''), r.skipped > 0);
      await load();
    });
  }

  function control(sec, item) {
    const key = `${sec.name}.${item.name}`;
    const set = (v) => {
      if (String(v) === String(item.value)) changes.delete(key);
      else changes.set(key, String(v));
      paintState();
    };
    const current = changes.has(key) ? changes.get(key) : item.value;
    if (item.kind === 'choice') {
      return h('select', { onchange: (e) => set(e.target.value) },
        item.choices.map((c) => h('option', { value: c.value, selected: c.value === current }, `${c.value} = ${c.label}`)));
    }
    if (item.kind === 'number') {
      return h('input', { type: 'number', min: item.min, max: item.max, step: item.step,
        value: current, oninput: (e) => set(e.target.value) });
    }
    return h('input', { type: 'text', value: current, spellcheck: false, oninput: (e) => set(e.target.value) });
  }

  function render() {
    clear(body);
    const q = search.value.trim().toLowerCase();
    let shown = 0;
    for (const sec of sections) {
      const items = sec.items.filter((it) => !/^Unused/.test(it.text) &&
        (!q || `${sec.name} ${it.name} ${it.where} ${it.text}`.toLowerCase().includes(q)));
      if (!items.length) continue;
      shown += items.length;
      const det = h('details', { open: Boolean(q) || sec.name === sections[0].name },
        h('summary', {}, h('strong', {}, sec.name), h('span', { class: 'muted' }, `  ${sec.help} (${items.length})`)));
      for (const it of items) {
        const key = `${sec.name}.${it.name}`;
        det.append(h('div', { class: 'setting' + (changes.has(key) ? ' changed' : ''), 'data-key': key },
          h('div', { class: 'row' }, h('span', { class: 'name' }, it.name), control(sec, it),
            h('span', { class: 'muted mono' }, it.range)),
          it.where ? h('div', { class: 'where' }, it.where) : null,
          it.text ? h('div', { class: 'help' }, it.text) : null));
      }
      body.append(h('div', { class: 'card' }, det));
    }
    if (loaded && !shown) body.append(h('p', { class: 'muted' }, 'Nothing to show.'));
    paintState();
  }

  function paintState() {
    applyBtn.disabled = revertBtn.disabled = changes.size === 0;
    count.textContent = changes.size ? `${changes.size} changed` : '';
    for (const el of body.querySelectorAll('.setting')) {
      el.classList.toggle('changed', changes.has(el.dataset.key));
    }
  }

  app.on('connect', () => { loaded = false; });
  app.on('disconnect', () => { sections = []; clear(body); });
  return { show() { if (app.link && !loaded) load(); } };
}
