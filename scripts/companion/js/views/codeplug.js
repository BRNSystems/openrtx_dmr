// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The codeplug through the radio's CSV export and import
// (docs/specs/config-files.md): channels, contacts and zones as tables.

import { bytesOf, textOf, parseCsv, toCsv } from '../hostlink.js';
import { h, clear, download, pickFiles } from '../ui.js';

export const id = 'codeplug';
export const title = 'Codeplug';

const TABLES = [
  { key: 'channels', mask: 2, path: '/config/channels.csv' },
  { key: 'contacts', mask: 1, path: '/config/contacts.csv' },
  { key: 'zones', mask: 4, path: '/config/zones.csv' },
];
const PAGE = 100;

export function init(root, app) {
  const data = {};   // key -> {header: [], rows: [[]], dirty}
  let active = 'channels';
  let page = 0;
  const tabs = h('div', { class: 'row' });
  const body = h('div', { class: 'scroll' });
  const filter = h('input', { type: 'search', placeholder: 'Filter rows', oninput: () => { page = 0; render(); } });
  const info = h('span', { class: 'muted' });

  root.append(h('h2', {}, 'Codeplug'),
    h('p', { class: 'muted' }, 'Exported from the radio as CSV, edited here, imported back. With csv_merge off (the default) a channel or contact with no row is deleted on import.'),
    h('div', { class: 'row' },
      h('button', { onclick: load }, 'Read from radio'),
      h('button', { class: 'primary', onclick: save }, 'Write to radio'),
      info),
    tabs,
    h('div', { class: 'row' }, filter,
      h('button', { onclick: addRow }, 'Add row'),
      h('button', { onclick: exportCsv }, 'Download CSV'),
      h('button', { onclick: importCsv }, 'Replace from CSV...')),
    body);

  async function load() {
    if (!app.link) return;
    await app.run(async () => {
      info.textContent = 'Reading...';
      await app.link.configExport();
      for (const t of TABLES) {
        let rows = [];
        try { rows = parseCsv(textOf(await app.link.fsRead(t.path))); } catch (e) {
          if (e.status !== -2) throw e;
        }
        data[t.key] = { header: rows[0] || ['number', 'name'], rows: rows.slice(1), dirty: false };
      }
      info.textContent = 'Read';
      renderTabs();
      render();
    });
    if (!data.channels) info.textContent = '';
  }

  async function save() {
    if (!app.link) return;
    let mask = 0;
    for (const t of TABLES) if (data[t.key]?.dirty) mask |= t.mask;
    if (!mask) { app.toast('Nothing changed'); return; }
    if (!confirm('Write the changed tables to the radio?')) return;
    await app.run(async () => {
      for (const t of TABLES) {
        const d = data[t.key];
        if (d?.dirty) await app.link.fsPut(t.path, bytesOf(toCsv([d.header, ...d.rows])));
      }
      const r = await app.link.configImport(mask);
      app.toast(`${r.applied} rows imported` + (r.skipped ? `, ${r.skipped} skipped (first: line ${r.first}${await refusal()})` : ''), r.skipped > 0);
      await load();
    });
  }

  /** The radio's reason for the last refused field, from its log file. */
  async function refusal() {
    try {
      const lines = textOf(await app.link.fsRead('/log/current.txt')).split('\n');
      const last = lines.reverse().find((l) => l.includes(' refused'));
      return last ? `: ${last.replace(/^.*config: /, '')}` : ', see the log';
    } catch (e) {
      return ', see the log';
    }
  }

  function renderTabs() {
    clear(tabs);
    for (const t of TABLES) {
      const d = data[t.key];
      tabs.append(h('button', { class: t.key === active ? 'primary' : '', onclick: () => { active = t.key; page = 0; renderTabs(); render(); } },
        `${t.key}${d ? ` (${d.rows.length})` : ''}${d?.dirty ? ' *' : ''}`));
    }
  }

  function render() {
    clear(body);
    const d = data[active];
    if (!d) return;
    const q = filter.value.trim().toLowerCase();
    const idx = d.rows.map((r, i) => i).filter((i) => !q || d.rows[i].join(' ').toLowerCase().includes(q));
    const pages = Math.max(1, Math.ceil(idx.length / PAGE));
    page = Math.min(page, pages - 1);
    const shown = idx.slice(page * PAGE, (page + 1) * PAGE);
    const table = h('table', {}, h('thead', {}, h('tr', {}, d.header.map((c) => h('th', {}, c)), h('th'))));
    const tb = h('tbody');
    for (const i of shown) {
      tb.append(h('tr', {}, d.header.map((c, col) => h('td', {},
        h('input', { value: d.rows[i][col] ?? '', spellcheck: false,
          oninput: (e) => { d.rows[i][col] = e.target.value; markDirty(d); } }))),
      h('td', {}, h('button', { class: 'danger', title: 'Delete row', onclick: () => {
        d.rows.splice(i, 1); markDirty(d); renderTabs(); render();
      } }, '\u00d7'))));
    }
    table.append(tb);
    body.append(table);
    if (pages > 1) {
      body.append(h('div', { class: 'row' },
        h('button', { disabled: page === 0, onclick: () => { page--; render(); } }, 'Previous'),
        `Page ${page + 1} of ${pages}`,
        h('button', { disabled: page >= pages - 1, onclick: () => { page++; render(); } }, 'Next')));
    }
  }

  function markDirty(d) {
    if (!d.dirty) { d.dirty = true; renderTabs(); }
  }

  function addRow() {
    const d = data[active];
    if (!d) return;
    const nums = d.rows.map((r) => Number(r[d.header.indexOf('number')]) || 0);
    const row = d.header.map(() => '');
    row[d.header.indexOf('number')] = String(Math.max(0, ...nums) + 1);
    d.rows.push(row);
    markDirty(d);
    page = Math.floor((d.rows.length - 1) / PAGE);
    filter.value = '';
    render();
  }

  function exportCsv() {
    const d = data[active];
    if (d) download(`${active}.csv`, toCsv([d.header, ...d.rows]), 'text/csv');
  }

  async function importCsv() {
    const [file] = await pickFiles('.csv');
    if (!file) return;
    const rows = parseCsv(await file.text());
    if (!rows.length) return;
    data[active] = { header: rows[0], rows: rows.slice(1), dirty: true };
    renderTabs();
    render();
  }

  app.on('disconnect', () => { for (const k of Object.keys(data)) delete data[k]; clear(body); clear(tabs); });
  renderTabs();
  return { show() { if (app.link && !data.channels) load(); } };
}
