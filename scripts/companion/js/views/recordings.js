// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The recorder: record, play here or on the radio, send on the air.

import { EVT, REC, fsJoin } from '../hostlink.js';
import { h, ask, bytesText, dataTable, download, pickFiles } from '../ui.js';

export const id = 'recordings';
export const title = 'Recordings';

const DIR = '/rec';
const STATES = ['idle', 'recording', 'playing', 'sending'];
const FRAMES_A_SECOND = 50;

export function init(root, app) {
  let playUrl = null, state = 0, timer = null;
  const info = h('span', { class: 'pill', role: 'status' }, '-');
  const player = h('audio', { controls: true, hidden: true });
  const body = h('div', { class: 'card' });
  const progress = h('progress', { hidden: true, max: 1, value: 0 });
  const act = (op, arg = '') => app.link && app.run(async () => { await app.link.recorder(op, arg); await status(); });
  const recordFrom = (source) => app.link && app.run(async () => {
    await app.link.command(0x6A, Uint8Array.of(REC.RECORD, source));
    await status();
  });
  root.append(h('h2', {}, 'Recordings'),
    h('div', { class: 'card' }, h('div', { class: 'row' }, info,
      h('button', { onclick: () => recordFrom(0) }, 'Record what is received'),
      h('button', { onclick: () => recordFrom(1) }, 'Record the microphone'),
      h('button', { onclick: () => act(REC.PAUSE) }, 'Pause or go on'),
      h('button', { onclick: () => act(REC.STOP) }, 'Stop'))),
    h('div', { class: 'row' }, h('button', { onclick: list }, 'Refresh'), h('button', { onclick: upload }, 'Add WAV files...'), progress), player, body);

  async function status() {
    if (!app.link) return;
    try {
      const s = await app.link.recorderStatus();
      const was = state;
      state = s.state;
      info.textContent = `${STATES[s.state] || s.state}${s.state ? ` ${s.name.replace(/^.*\//, '')} ${(s.frames / FRAMES_A_SECOND).toFixed(0)} s` : ''}${s.flags & 0x20 ? ', paused' : ''}`;
      if (was === 1 && s.state !== 1) list();
    } catch (e) { info.textContent = e.message; }
  }

  async function list() {
    if (!app.link) return;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty(DIR)).filter((e) => !e.isDir).sort((a, b) => b.name.localeCompare(a.name));
      body.replaceChildren(dataTable(['Name', 'Size', ''], files.map((f) => {
        const path = fsJoin(DIR, f.name);
        return [f.name, bytesText(f.size), h('div', { class: 'row' },
          h('button', { onclick: () => get(path, f, true) }, 'Play here'),
          h('button', { onclick: () => act(REC.PLAY, path) }, 'On the radio'),
          h('button', { onclick: () => get(path, f, false) }, 'Save'),
          h('button', { class: 'tx', onclick: () => send(path) }, 'Transmit...'),
          h('button', { class: 'danger', onclick: async () => {
            if (await ask('Delete the recording?', path, 'Delete', true)) { await app.run(() => app.link.fsRemove(path)); list(); }
          } }, 'Delete'))];
      }), 'No recordings.'));
    });
  }

  async function get(path, f, play) {
    await app.run(async () => {
      progress.hidden = false;
      progress.max = Math.max(1, f.size);
      const data = await app.link.fsRead(path, (n) => { progress.value = n; });
      if (!play) { download(f.name, data, 'audio/wav'); return; }
      if (playUrl) URL.revokeObjectURL(playUrl);
      playUrl = URL.createObjectURL(new Blob([data], { type: 'audio/wav' }));
      player.src = playUrl;
      player.hidden = false;
      player.play().catch(() => {});
    });
    progress.hidden = true;
  }

  async function send(path) {
    if (await app.confirmTx('Send this recording on the air?', [['Recording', path]])) act(REC.SEND, path);
  }

  async function upload() {
    for (const f of await pickFiles('.wav,audio/wav', true)) {
      await app.run(async () => {
        const data = new Uint8Array(await f.arrayBuffer());
        progress.hidden = false;
        progress.max = Math.max(1, data.length);
        await app.link.fsStore(fsJoin(DIR, f.name), data, (n) => { progress.value = n; });
      });
    }
    progress.hidden = true;
    list();
  }

  app.on('connect', (link) => link.on(EVT.RECORDER, () => status()));
  // Turning the switch off ends what is being sent, as releasing the PTT does
  app.on('allow', (on) => { if (!on && app.link && state === 3) act(REC.STOP); });
  return {
    show() { if (app.link) { list(); status(); } timer = setInterval(status, 1000); },
    hide() { clearInterval(timer); },
  };
}
