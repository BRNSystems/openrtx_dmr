// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import { fsJoin, textOf } from '../hostlink.js';
import { ask, h, clear, download, pickFiles, dropZone, bytesText } from '../ui.js';

export const id = 'files';
export const title = 'Files';

const REC = 0x03;   // recorder: play

export function init(root, app) {
  let path = '/';
  const crumbs = h('div', { class: 'row mono' });
  const list = h('tbody');
  const usage = h('span', { class: 'muted' });
  const preview = h('pre', { class: 'log', hidden: true });
  const progress = h('progress', { hidden: true, max: 1, value: 0 });
  const player = h('audio', { controls: true, hidden: true });
  const drop = h('div', { class: 'drop' }, 'Drop files here to upload to this folder');
  let playUrl = null;

  root.append(h('h2', {}, 'Files'),
    h('p', { class: 'muted' }, 'The radio\'s flash file system (littlefs). Recordings are in /rec.'),
    h('div', { class: 'card' },
      crumbs,
      h('div', { class: 'row' },
        h('button', { onclick: () => go(path) }, 'Refresh'),
        h('button', { onclick: upload }, 'Upload...'),
        h('button', { onclick: mkdir }, 'New folder'),
        h('button', { onclick: () => go('/rec') }, 'Recordings'),
        usage, progress),
      player,
      h('div', { class: 'scroll' }, h('table', {},
        h('thead', {}, h('tr', {}, h('th', {}, 'Name'), h('th', {}, 'Size'), h('th', {}, ''))), list))),
    drop, preview);

  dropZone(drop, (files) => send(files));

  function paintCrumbs() {
    clear(crumbs);
    const parts = path.split('/').filter(Boolean);
    crumbs.append(h('button', { class: 'ghost', onclick: () => go('/') }, '/'));
    let acc = '';
    for (const p of parts) {
      acc += '/' + p;
      const target = acc;
      crumbs.append(h('button', { class: 'ghost', onclick: () => go(target) }, p), '/');
    }
  }

  async function go(to) {
    if (!app.link) return;
    path = to;
    paintCrumbs();
    preview.hidden = true;
    await app.run(async () => {
      const entries = await app.link.fsList(to);
      entries.sort((a, b) => (b.isDir - a.isDir) || a.name.localeCompare(b.name));
      clear(list);
      if (to !== '/') {
        list.append(h('tr', {}, h('td', {}, h('button', { class: 'ghost', onclick: () => go(to.replace(/\/[^/]*$/, '') || '/') }, '..')), h('td'), h('td')));
      }
      for (const e of entries) list.append(row(e));
      const fs = await app.link.fsInfo();
      usage.textContent = `${bytesText(fs.used * fs.block)} of ${bytesText(fs.count * fs.block)} used`;
    });
  }

  function row(e) {
    const full = fsJoin(path, e.name);
    const isWav = /\.wav$/i.test(e.name);
    const isText = /\.(txt|ini|csv|log|json|md)$/i.test(e.name);
    return h('tr', {},
      h('td', {}, e.isDir
        ? h('button', { class: 'ghost', onclick: () => go(full) }, e.name + '/')
        : e.name),
      h('td', { class: 'mono' }, e.isDir ? '' : bytesText(e.size)),
      h('td', {}, h('div', { class: 'row' },
        e.isDir ? null : h('button', { onclick: () => fetchFile(full, e, 'download') }, 'Download'),
        isWav ? h('button', { onclick: () => fetchFile(full, e, 'play') }, 'Play here') : null,
        (path === '/rec' && !e.isDir) ? h('button', { onclick: () => app.run(() =>
          app.link.recorder(REC, full)) }, 'Play on radio') : null,
        isText ? h('button', { onclick: () => fetchFile(full, e, 'view') }, 'View') : null,
        h('button', { onclick: () => rename(full) }, 'Rename'),
        h('button', { class: 'danger', onclick: () => remove(full, e) }, 'Delete'))));
  }

  async function fetchFile(full, e, what) {
    await app.run(async () => {
      progress.hidden = false; progress.max = Math.max(e.size, 1);
      const data = await app.link.fsRead(full, (n) => { progress.value = n; });
      progress.hidden = true;
      if (what === 'download') download(e.name, data);
      else if (what === 'view') {
        preview.textContent = textOf(data.subarray(0, 65536));
        preview.hidden = false;
      } else {
        if (playUrl) URL.revokeObjectURL(playUrl);
        playUrl = URL.createObjectURL(new Blob([data], { type: 'audio/wav' }));
        player.src = playUrl;
        player.hidden = false;
        player.play().catch(() => {});
      }
    });
    progress.hidden = true;
  }

  async function remove(full, e) {
    if (!await ask('Delete?', `${full}${e.isDir ? ' and everything in it' : ''}`, 'Delete', true)) return;
    await app.run(() => app.link.fsRemoveTree(full));
    go(path);
  }

  async function rename(full) {
    const to = prompt('New path', full);
    if (!to || to === full) return;
    await app.run(() => app.link.fsRename(full, to));
    go(path);
  }

  async function mkdir() {
    const name = prompt('Folder name');
    if (!name) return;
    await app.run(() => app.link.fsMkdir(fsJoin(path, name)));
    go(path);
  }

  async function upload() { send(await pickFiles('', true)); }

  async function send(files) {
    for (const f of files) {
      await app.run(async () => {
        const data = new Uint8Array(await f.arrayBuffer());
        progress.hidden = false; progress.max = Math.max(data.length, 1);
        await app.link.fsPut(fsJoin(path, f.name), data, (n) => { progress.value = n; });
        app.toast(`Uploaded ${f.name}`);
      });
    }
    progress.hidden = true;
    go(path);
  }

  app.on('disconnect', () => { clear(list); usage.textContent = ''; });
  return { show() { if (app.link) go(path); } };
}
