// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Files and zones to another radio, over DMR data (docs/specs/file-transfer.md).

import { STATUS_NAMES, fsJoin, parseCsv, textOf } from '../hostlink.js';
import { h, bytesText, pairs, pickFiles } from '../ui.js';

export const id = 'transfer';
export const title = 'Transfer';

const LIMIT = 65536;
const ID_MAX = 16777215;

export function init(root, app) {
  let timer = null, state = 'idle';
  const idIn = h('input', { type: 'number', min: 1, max: ID_MAX, id: 'xfer-id', placeholder: 'DMR ID' });
  const groupIn = h('input', { type: 'checkbox', id: 'xfer-group', onchange: () => { spareRow.hidden = !groupIn.checked; } });
  const spareIn = h('input', { type: 'number', min: 0, max: 100, value: '50', id: 'xfer-spare' });
  const spareRow = h('div', { class: 'row', hidden: true }, h('label', { for: 'xfer-spare' }, 'Spare, %'), spareIn,
    h('span', { class: 'muted' }, 'Extra blocks: nobody asks for a lost one.'));
  const pathIn = h('input', { list: 'xfer-files', id: 'xfer-path', placeholder: '/scripts/x.rtx', spellcheck: 'false' });
  const paths = h('datalist', { id: 'xfer-files' });
  const dirIn = h('select', { 'aria-label': 'Folder', onchange: listDir });
  const zoneIn = h('select', { 'aria-label': 'Zone' });
  const inIn = h('select', { 'aria-label': 'Received zone' });
  const status = h('div'), progress = h('progress', { max: 1, value: 0, hidden: true });

  root.append(h('h2', {}, 'Transfer by radio'),
    h('p', { class: 'muted' }, 'To another radio with this firmware, over DMR data, on a DMR channel both hear. At most 64 kB; a kilobyte takes some 20 seconds. The other radio needs its setting file_rx on.'),
    h('div', { class: 'card' }, h('h3', {}, 'State'), status, progress,
      h('div', { class: 'row' }, h('button', { onclick: () => app.link && app.run(async () => { await app.link.xferCancel(); poll(); }) }, 'Cancel'))),
    h('div', { class: 'card' }, h('h3', {}, 'Send a file'),
      h('div', { class: 'row' }, h('label', { for: 'xfer-id' }, 'To'), idIn, h('label', { for: 'xfer-group' }, groupIn, ' talk group, to everybody there')), spareRow,
      h('div', { class: 'row' }, h('label', { for: 'xfer-path' }, 'File'), dirIn, pathIn, paths, h('button', { onclick: upload }, 'From this computer...')),
      h('div', { class: 'row' }, h('button', { class: 'tx', onclick: () => send(pathIn.value.trim()) }, 'Send...'))),
    h('div', { class: 'card' }, h('h3', {}, 'Zones'),
      h('p', { class: 'muted' }, 'A zone with its channels and contacts, as one file.'),
      h('div', { class: 'row' }, zoneIn, h('button', { class: 'tx', onclick: sendZone }, 'Send this zone...')),
      h('div', { class: 'row' }, inIn, h('button', { onclick: takeZone }, 'Take this received zone'))));

  async function lists() {
    if (!app.link) return;
    await app.run(async () => {
      const dirs = (await app.link.fsListOrEmpty('/')).filter((e) => e.isDir).map((e) => `/${e.name}`).sort();
      const was = dirIn.value;
      dirIn.replaceChildren(...dirs.map((d) => h('option', { value: d }, d)));
      if (dirs.includes(was)) dirIn.value = was;
      const zones = await app.link.fsReadOrNull('/config/zones.csv');
      const rows = zones ? parseCsv(textOf(zones)) : [];
      const at = (name) => rows[0]?.indexOf(name) ?? -1;
      zoneIn.replaceChildren(...rows.slice(1).map((r) => h('option', { value: r[at('number')] }, `${r[at('number')]}: ${r[at('name')]}`)));
      if (rows.length < 2) zoneIn.replaceChildren(h('option', { value: '' }, 'read the codeplug first'));
      const found = [];
      for (const d of ['/inbox', '/share']) {
        for (const e of await app.link.fsListOrEmpty(d)) if (!e.isDir && /\.csv$/i.test(e.name)) found.push(fsJoin(d, e.name));
      }
      inIn.replaceChildren(...(found.length ? found.map((f) => h('option', { value: f }, f)) : [h('option', { value: '' }, 'none')]));
    });
    listDir();
  }
  async function listDir() {
    if (!app.link || !dirIn.value) return;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty(dirIn.value)).filter((e) => !e.isDir);
      paths.replaceChildren(...files.map((e) => h('option', { value: fsJoin(dirIn.value, e.name) }, bytesText(e.size))));
    });
  }
  async function upload() {
    const [f] = await pickFiles();
    if (!f || !app.link) return;
    if (f.size > LIMIT) { app.toast('At most 64 kB', true); return; }
    await app.run(async () => {
      const path = `/msg/${f.name}`;
      await app.link.fsStore(path, new Uint8Array(await f.arrayBuffer()));
      pathIn.value = path;
    });
  }

  async function send(path) {
    const to = Number(idIn.value), group = groupIn.checked;
    if (!Number.isInteger(to) || to < 1 || to > ID_MAX) { app.toast('To whom? A DMR ID, or a talk group', true); idIn.focus(); return; }
    if (!app.link || !path) { app.toast('Choose a file', true); return; }
    const entry = await app.run(() => app.link.fsStat(path));
    if (!entry) return;
    if (entry.size > LIMIT) { app.toast('At most 64 kB', true); return; }
    if (!await app.confirmTx('Send this file?', [['File', `${path}, ${bytesText(entry.size)}`], ['To', group ? `talk group ${to}, everybody there` : `DMR ID ${to}`]])) return;
    await app.run(() => app.link.xferSend(to, path, group, Number(spareIn.value)));
    poll();
  }
  async function sendZone() {
    if (!app.link || !zoneIn.value) return;
    const path = await app.run(() => app.link.zoneExport(Number(zoneIn.value)));
    if (path) { pathIn.value = path; send(path); }
  }
  async function takeZone() {
    if (!app.link || !inIn.value) return;
    await app.run(async () => {
      const r = await app.link.zoneImport(inIn.value);
      app.toast(`Zone ${r.zone}: ${r.added} added, ${r.reused} were there, ${r.skipped} left out`);
    });
  }

  async function poll() {
    if (!app.link) return;
    try {
      const x = await app.link.xferStatus();
      if (state === 'active' && x.state !== 'active') lists();
      state = x.state;
      status.replaceChildren(pairs([['State', `${x.state}${x.state === 'idle' ? '' : `, ${x.direction}`}`],
        ...(x.name ? [['File', x.name], ['Other radio', x.peer]] : []),
        ...(x.count ? [['Pieces', `${x.chunk} of ${x.count}, ${x.retries} repeated`]] : []),
        ...(x.state === 'failed' ? [['Error', STATUS_NAMES[-x.error] || String(x.error)]] : [])]));
      progress.hidden = x.state !== 'active';
      progress.max = Math.max(1, x.count);
      progress.value = x.chunk;
    } catch (e) { status.replaceChildren(h('p', { class: 'warn' }, e.message)); }
  }

  app.on('allow', (on) => { if (!on && app.link && state === 'active') app.run(() => app.link.xferCancel()); });
  app.on('disconnect', () => { state = 'idle'; });
  return {
    show() { if (app.link) { lists(); poll(); } timer = setInterval(poll, 1000); },
    hide() { clearInterval(timer); },
  };
}
