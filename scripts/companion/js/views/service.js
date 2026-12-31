// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Care of the radio: backup and restore, voice files, the user database,
// logs, memory, addresses, and how to update the firmware.

import { textOf, bytesOf } from '../hostlink.js';
import { USERDB_PATH, buildUserdb, parseTar, parseUsers, tarPieces } from '../formats.js';
import { h, ask, bytesText, dataTable, download, many, pairs, parts, pickFiles, when } from '../ui.js';

export const id = 'service';
export const title = 'Service';

// Left out of a backup unless asked: large, or made anew by the radio
const LARGE = ['/voice', '/db', '/rec', '/sstv', '/screens', '/log'];
const VOICE = [
  { name: 'Voice prompts', path: '/voice/prompts.vpc', magic: [0x56, 0x50, 0, 0], file: 'voiceprompts.vpc' },
  { name: 'Words read aloud', path: '/voice/words.vpw', magic: [0x4F, 0x56, 0x57, 0x44], file: 'voicewords.vpw' }];

const hex = (b) => [...b].map((v) => v.toString(16).padStart(2, '0')).join('');
const stamp = () => when(new Date()).replace(/[-:]/g, '').replace(' ', '-');

export function init(root, app) {
  const progress = h('progress', { hidden: true, max: 1, value: 0 }), doing = h('span', { class: 'muted', role: 'status' });
  let stop = false, busy = false;
  const cancel = h('button', { hidden: true, onclick: () => { stop = true; } }, 'Cancel');

  /** Run a long task: one at a time, with the progress shown and Cancel. */
  async function long(fn) {
    if (!app.link) { app.toast('Not connected', true); return; }
    if (busy) { app.toast('Something is still running', true); return; }
    busy = true; stop = false; cancel.hidden = progress.hidden = false;
    await app.run(() => fn((text, done, all) => {
      if (stop) throw new Error('Canceled');
      doing.textContent = text;
      progress.max = Math.max(1, all); progress.value = done;
    }));
    busy = false; cancel.hidden = progress.hidden = true; doing.textContent = '';
  }

  // -- Backup --------------------------------------------------------------------------
  const allIn = h('input', { type: 'checkbox' });
  const chosen = h('div', { class: 'card', hidden: true });

  async function walk(dir, out, skip, report) {
    for (const e of await app.link.fsListOrEmpty(dir)) {
      const path = `${dir === '/' ? '' : dir}/${e.name}`;
      if (skip.includes(path)) continue;
      report(`Listing ${path}`, 0, 1);
      if (e.isDir) await walk(path, out, skip, report); else out.push({ path, size: e.size });
    }
    return out;
  }
  const backupFiles = () => long(async (report) => {
    await app.link.configSave();
    const files = await walk('/', [], allIn.checked ? [] : LARGE, report);
    const total = files.reduce((n, f) => n + f.size, 0), out = [];
    let done = 0;
    for (const f of files) {
      out.push({ name: `files${f.path}`, data: await app.link.fsRead(f.path, (n) => report(f.path, done + n, total)) });
      done += f.size;
    }
    download(`openrtx-files-${stamp()}.tar`, tarPieces(out), 'application/x-tar');
    app.toast(`${many(files.length, 'file')}, ${bytesText(total)}`);
  });
  const backupImages = () => long(async (report) => {
    const areas = await app.link.nvmAreas(), out = [];
    const total = areas.reduce((n, a) => n + a.size, 0);
    const manifest = { radio: app.info.name, time: new Date().toISOString(), verified: false, areas: [] };
    let done = 0;
    for (const a of areas) {
      const data = await app.link.nvmRead(a, (n) => report(a.name, done + n, total));
      done += a.size;
      const slug = a.name.toLowerCase().replace(/[^\p{L}\p{N}]/gu, '_').replace(/^_+|_+$/g, '');
      const file = `${String(a.index).padStart(2, '0')}-${slug}.bin`;
      out.push({ name: file, data });
      manifest.areas.push({ index: a.index, name: a.name, size: a.size, erase_size: a.eraseSize, flags: a.flags, file,
        sha256: hex(new Uint8Array(await crypto.subtle.digest('SHA-256', data))) });
    }
    out.unshift({ name: 'manifest.json', data: bytesOf(JSON.stringify(manifest, null, 2) + '\n') });
    download(`openrtx-memory-${stamp()}.tar`, tarPieces(out), 'application/x-tar');
    app.toast(`${areas.length} memory areas, ${bytesText(total)}`);
  });

  async function openBackup() {
    const [file] = await pickFiles('.tar');
    if (!file) return;
    const all = await app.run(async () => parseTar(new Uint8Array(await file.arrayBuffer())));
    if (!all) return;
    const files = all.filter((f) => f.name.startsWith('files/') && !f.name.split('/').includes('..'))
      .map((f) => ({ path: f.name.slice(5), data: f.data }));
    if (!files.length) {
      app.toast(all.some((f) => f.name === 'manifest.json') ? 'This holds memory images: only "rtxctl.py restore" writes those.' : 'No files of a radio in it', true);
      return;
    }
    const dirs = [...new Set(files.map((f) => `/${f.path.split('/')[1]}${f.path.split('/').length > 2 ? '/' : ''}`))].sort();
    const boxes = dirs.map((d) => ({ d, box: h('input', { type: 'checkbox', checked: true }) }));
    chosen.replaceChildren(h('h3', {}, file.name), h('p', {}, 'Which of it to write to the radio. Files there with the same names are replaced, others stay.'),
      h('div', { class: 'pick' }, boxes.map(({ d, box }) => {
        const inside = files.filter((f) => (d.endsWith('/') ? f.path.startsWith(d) : f.path === d));
        return h('label', {}, box, ` ${d} (${inside.length}, ${bytesText(inside.reduce((n, f) => n + f.data.length, 0))})`);
      })),
      h('div', { class: 'row' }, h('button', { class: 'primary', onclick: () => {
        const want = files.filter((f) => boxes.some(({ d, box }) => box.checked && (d.endsWith('/') ? f.path.startsWith(d) : f.path === d)));
        restore(want);
      } }, 'Write to radio'), h('button', { onclick: () => { chosen.hidden = true; } }, 'Cancel')));
    chosen.hidden = false;
  }
  async function restore(files) {
    if (!files.length || !await ask('Write the files to the radio?', `${many(files.length, 'file')}. Settings and the codeplug tables in /config are applied at the end.`, 'Write')) return;
    await long(async (report) => {
      const total = files.reduce((n, f) => n + f.data.length, 0);
      let done = 0;
      for (const f of files) {
        await app.link.fsStore(f.path, f.data, (n) => report(f.path, done + n, total));
        done += f.data.length;
      }
      if (files.some((f) => f.path === '/config/settings.ini')) await app.link.configReload();
      const mask = [['contacts', 1], ['channels', 2], ['zones', 4]]
        .reduce((m, [n, bit]) => m | (files.some((f) => f.path === `/config/${n}.csv`) ? bit : 0), 0);
      if (mask) {
        const r = await app.link.configImport(mask);
        if (r.skipped) app.toast(`${r.skipped} codeplug rows refused, the first in line ${r.first}`, true);
      }
      app.toast(`${many(files.length, 'file')} written`);
      chosen.hidden = true;
    });
  }

  const backup = h('div', {},
    h('div', { class: 'card' }, h('h3', {}, 'Files'),
      h('p', { class: 'muted' }, 'Settings, codeplug tables, messages, scripts and lists, as a tar archive. It holds the keys and messages in the clear: keep it where others cannot read it. Read the codeplug (page Codeplug) first, so its tables are fresh.'),
      h('div', { class: 'row' }, h('button', { class: 'primary', onclick: backupFiles }, 'Save the files'), h('label', {}, allIn, ' also recordings, pictures, voice, logs'),
        h('button', { onclick: openBackup }, 'Restore from a backup...')), chosen),
    h('div', { class: 'card' }, h('h3', {}, 'Memory images'),
      h('p', { class: 'muted' }, 'All memory of the radio byte by byte, with the calibration: make one before the first update. Some minutes. Unpacked, it is a backup of rtxctl.py; only "rtxctl.py restore" writes one back.'),
      h('button', { onclick: backupImages }, 'Save the memory')));

  // -- Voice and user database ------------------------------------------------------------
  const dataBody = h('div');
  const prefixIn = h('input', { placeholder: 'as 230,231', 'aria-label': 'Only IDs starting with' });
  async function paintData() {
    if (!app.link) return;
    await app.run(async () => {
      const size = async (path) => { try { return bytesText((await app.link.fsStat(path)).size); } catch (e) { if (e.status === -2) return 'not on the radio'; throw e; } };
      const fs = await app.link.fsInfo();
      const rows = [];
      for (const v of VOICE) rows.push([v.name, await size(v.path)]);
      rows.push(['User database', await size(USERDB_PATH)], ['Free', bytesText((fs.count - fs.used) * fs.block)]);
      dataBody.replaceChildren(pairs(rows));
    });
  }
  async function putChecked(path, data, report) {
    await app.link.fsStore(path, data, (n) => report(path, n, data.length));
    if ((await app.link.fsStat(path)).size !== data.length) throw new Error(`${path} is not whole on the radio`);
  }
  async function voice() {
    const files = await pickFiles('.vpc,.vpw', true);
    await long(async (report) => {
      for (const f of files) {
        const data = new Uint8Array(await f.arrayBuffer());
        const v = VOICE.find((x) => x.magic.every((m, i) => data[i] === m));
        if (!v) throw new Error(`${f.name} is no voice file of OpenRTX`);
        await putChecked(v.path, data, report);
        app.toast(`${v.name} written: used after the next power-on`);
      }
    });
    paintData();
  }
  async function users() {
    const [f] = await pickFiles('.csv');
    if (!f) return;
    await long(async (report) => {
      const list = parseUsers(await f.text(), prefixIn.value.split(',').map((p) => p.trim()).filter(Boolean));
      if (!list.length) throw new Error('No users in it');
      const data = buildUserdb(list), fs = await app.link.fsInfo();
      if (!await ask('Write the user database?', `${list.length} users, ${bytesText(data.length)}. Free on the radio: ${bytesText((fs.count - fs.used) * fs.block)}.`, 'Write')) return;
      await putChecked(USERDB_PATH, data, report);
      app.toast(`${list.length} users written`);
    });
    paintData();
  }
  const data = h('div', {}, h('div', { class: 'card' }, dataBody),
    h('div', { class: 'card' }, h('h3', {}, 'Voice'), h('p', { class: 'muted' }, 'voiceprompts.vpc and voicewords.vpw, from the folder of the firmware.'),
      h('button', { onclick: voice }, 'Choose voice files...')),
    h('div', { class: 'card' }, h('h3', {}, 'DMR user database'),
      h('p', { class: 'muted' }, 'Names for DMR IDs, from a CSV with the columns RADIO_ID, CALLSIGN and FIRST_NAME, as radioid.net gives it. The whole list is several megabytes: take the countries you hear.'),
      h('div', { class: 'row' }, h('label', {}, 'IDs from'), prefixIn, h('button', { onclick: users }, 'Choose a CSV...'))));

  // -- Diagnostics ----------------------------------------------------------------------------
  const out = h('pre', { class: 'log', tabindex: 0 }), tables = h('div');
  const consoleText = h('pre', { class: 'log', tabindex: 0 });
  const show = (fn) => app.link && app.run(async () => {
    tables.replaceChildren();
    out.textContent = '...';
    try { out.textContent = await fn(); } catch (e) { out.textContent = ''; throw e; }
  });
  const logFile = (path) => show(async () => { const d = await app.link.fsReadOrNull(path); return d ? textOf(d) || '(empty)' : `${path} is not there`; });
  const memory = () => show(async () => {
    const m = await app.link.memory(), st = await app.link.stacks();
    tables.replaceChildren(m.size ? pairs([['Heap', bytesText(m.size)], ['Free now', bytesText(m.free)], ['Free at the lowest', bytesText(m.lowest)]])
      : h('p', { class: 'muted' }, 'This radio does not count its heap.'),
    dataTable(['Thread', 'Stack', 'Most used', 'Never used'], st.map((s) => [s.name, s.size, s.size - s.free, s.free]), 'This radio does not measure its stacks.'));
    return '';
  });
  const addresses = () => show(async () => {
    tables.replaceChildren(dataTable(['Address', 'Value'], await app.link.netAddresses(), 'None.'));
    return '';
  });
  const report = () => long(async (step) => {
    let text = `${app.info.name}, host link ${app.info.version}, ${new Date().toISOString()}\n`;
    const parts2 = [['crash report', () => app.link.crash()], ['trace', () => app.link.trace()],
      ['memory', async () => JSON.stringify(await app.link.memory())], ['stacks', async () => (await app.link.stacks()).map((s) => `${s.name} ${s.size} ${s.free}`).join('\n')],
      ['log', async () => textOf(await app.link.fsReadOrNull('/log/current.txt') || new Uint8Array(0))],
      ['previous log', async () => textOf(await app.link.fsReadOrNull('/log/previous.txt') || new Uint8Array(0))]];
    for (const [i, [name, fn]] of parts2.entries()) {
      step(name, i, parts2.length);
      let t; try { t = await fn(); } catch (e) { t = `(${e.message})`; }
      text += `\n== ${name}\n${t}\n`;
    }
    download(`openrtx-report-${stamp()}.txt`, text, 'text/plain');
  });
  const diagnostics = h('div', {}, h('div', { class: 'row' },
    h('button', { onclick: () => logFile('/log/current.txt') }, 'Log'), h('button', { onclick: () => logFile('/log/previous.txt') }, 'Log before'),
    h('button', { onclick: () => show(() => app.link.crash()) }, 'Crash report'), h('button', { onclick: () => show(async () => (await app.link.trace()) || '(empty)') }, 'Trace'),
    h('button', { onclick: memory }, 'Memory, stacks'), h('button', { onclick: addresses }, 'Addresses'),
    h('button', { class: 'primary', onclick: report, title: 'All of it in one file. It may hold callsigns and what you did: read it before you pass it on' }, 'Save a report')),
  tables, out, h('h3', {}, 'What the radio writes now'), consoleText);

  // -- Firmware --------------------------------------------------------------------------------------
  const version = h('div');
  const firmware = h('div', { class: 'card' }, version, h('p', {}, 'The firmware is written over USB in the DFU mode of the radio, with the tools of this repository; a web page is not trusted with it.'),
    h('ol', {}, ['Save the files and, before the first time, the memory: page Backup.', 'Get or build the image of your radio: the MD-UV380 with 5 W and the one with 10 W take different ones.',
      'Settings > Bootloader on the radio, or scripts/rtxctl.py dfu. The radio then waits for the new firmware; to leave without, switch it off and on, or take out the battery.',
      'Write it with the script for your radio, as docs/guide/installing.md shows.', 'After the start look at Diagnostics > Crash report, and write the voice files again if they changed.'].map((t) => h('li', {}, t))));
  const paintVersion = () => version.replaceChildren(pairs([['Radio', app.info ? app.info.name : 'not connected'], ['Host link', app.info ? `version ${app.info.version}` : '-']]));

  const tabs = parts([{ id: 'backup', title: 'Backup', el: backup }, { id: 'data', title: 'Voice, users', el: data },
    { id: 'diagnostics', title: 'Diagnostics', el: diagnostics }, { id: 'firmware', title: 'Firmware', el: firmware }],
  (which) => { if (which === 'data') paintData(); if (which === 'firmware') paintVersion(); });
  root.append(h('h2', {}, 'Service'), tabs.bar, h('div', { class: 'row' }, progress, doing, cancel), backup, data, diagnostics, firmware);

  app.on('connect', (link) => {
    link.onText = (t) => { consoleText.textContent = (consoleText.textContent + t).slice(-20000); };
  });
  app.on('disconnect', () => { stop = true; });
  return { show() { if (tabs.current === 'data') paintData(); } };
}
