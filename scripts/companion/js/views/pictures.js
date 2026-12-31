// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SSTV: the pictures saved on the radio, the one being received, sending one.

import { EVT, rgb565, fsJoin, textOf } from '../hostlink.js';
import { bmpBytes, parseBmp, sstvName } from '../formats.js';
import { readSettings } from '../settingsini.js';
import { h, ask, bytesText, clear, download, dropZone, many, pairs, parts, pickFiles, pictureCanvas } from '../ui.js';

export const id = 'pictures';
export const title = 'Pictures';

const TX_WIDTH = 320, TX_HEIGHT = 256;       // The most a mode carries
const TX_PATH = '/msg/sstv_tx.bmp';
const LIVE_WIDTH = 160, LIVE_HEIGHT = 128;   // As the radio's screen shows it
const ROWS_A_ROUND = 32;

const savePng = (canvas, name) => canvas.toBlob((b) => download(name, b, 'image/png'));

export function init(root, app) {
  let visible = false, timer = null, working = false;

  // -- Gallery ------------------------------------------------------------------------
  let dir = '/sstv';
  const dirIn = h('select', { 'aria-label': 'Folder', onchange: () => { dir = dirIn.value; list(); } },
    [['/sstv', 'Received pictures'], ['/screens', 'Screenshots of the radio'], ['/msg', 'Pictures sent from here']]
      .map(([v, t]) => h('option', { value: v }, t)));
  const gallery = h('div', { class: 'gallery' });
  const galleryInfo = h('p', { class: 'muted' });
  const saved = h('div', {}, h('div', { class: 'row' }, dirIn, h('button', { onclick: list }, 'Refresh')), galleryInfo, gallery);
  let round = 0;

  async function list() {
    if (!app.link) return;
    const mine = ++round, from = dir;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty(from)).filter((e) => !e.isDir && /\.bmp$/i.test(e.name))
        .sort((a, b) => b.name.localeCompare(a.name));
      if (mine !== round) return;
      clear(gallery);
      galleryInfo.textContent = files.length ? many(files.length, 'picture') : 'No pictures. The setting sstv_save keeps those received.';
      for (const f of files) {
        if (mine !== round || !app.link || !visible) return;
        gallery.append(await figure(from, f));
      }
    });
  }

  async function figure(from, f) {
    const path = fsJoin(from, f.name), info = sstvName(f.name);
    const data = await app.link.fsRead(path);
    let picture;
    try { picture = pictureCanvas(parseBmp(data)); } catch (e) { picture = h('p', { class: 'warn' }, e.message); }
    picture.setAttribute('aria-label', f.name);
    const png = f.name.replace(/\.bmp$/i, '.png');
    return h('figure', {}, picture,
      h('figcaption', {}, info ? `${info.mode} ${info.time}`.trim() : f.name, ` (${bytesText(f.size)})`),
      h('div', { class: 'row' },
        picture instanceof HTMLCanvasElement ? h('button', { onclick: () => savePng(picture, png) }, 'Save') : null,
        picture instanceof HTMLCanvasElement ? h('button', { onclick: () => { place(picture); tabs.select('send'); } }, 'Send') : null,
        h('button', { class: 'danger', onclick: async () => {
          if (await ask('Delete the picture?', path, 'Delete', true)) { await app.run(() => app.link.fsRemove(path)); list(); }
        } }, 'Delete')));
  }

  // -- Receiving ---------------------------------------------------------------------------
  const live = h('canvas', { width: LIVE_WIDTH, height: LIVE_HEIGHT, class: 'picture live', role: 'img', 'aria-label': 'Picture on the radio' });
  const liveInfo = h('div');
  const receiving = h('div', {}, h('p', { class: 'muted' }, 'The picture on the radio in the mode SSTV, as it comes in, at the size of its screen.'),
    h('div', { class: 'card' }, liveInfo, live, h('div', { class: 'row' },
      h('button', { onclick: () => readLive(true) }, 'Read all of it'), h('button', { onclick: () => savePng(live, 'sstv.png') }, 'Save'))));
  const liveCtx = live.getContext('2d');
  let nextRow = 0, shownPicture = null;

  async function readLive(all) {
    if (!app.link || working) return;
    working = true;
    try {
      const st = await app.link.sstvStatus();
      liveInfo.replaceChildren(pairs([['State', !st.supported ? 'not supported by this radio'
        : (st.receiving ? `receiving ${st.mode}, line ${st.last} of ${st.rows}` : (st.shown ? `${st.mode} shown` : 'waiting for a picture'))],
      ['Pictures since power-on', st.pictures]]));
      const key = `${st.pictures}.${st.mode}`;
      if (key !== shownPicture || all) { shownPicture = key; nextRow = 0; }
      if (!st.shown || !st.supported) return;
      // The rows come from the top: read on from the last one there was
      const until = st.receiving && st.rows ? Math.min(LIVE_HEIGHT, Math.floor(st.last / st.rows * LIVE_HEIGHT)) : LIVE_HEIGHT;
      for (let n = 0; nextRow < until && (all || n < ROWS_A_ROUND); nextRow++, n++) {
        const px = await app.link.sstvRow(nextRow);
        const row = liveCtx.createImageData(LIVE_WIDTH, 1);
        for (let x = 0; x < Math.min(LIVE_WIDTH, px.length); x++) row.data.set([...rgb565(px[x]), 255], x * 4);
        liveCtx.putImageData(row, 0, nextRow);
      }
    } catch (err) {
      liveInfo.replaceChildren(h('p', { class: 'warn' }, err.message));
    } finally { working = false; }
  }

  // -- Sending ---------------------------------------------------------------------------------
  const canvas = h('canvas', { width: TX_WIDTH, height: TX_HEIGHT, class: 'picture live', role: 'img', 'aria-label': 'Picture to send' });
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  let source = null;
  const fitIn = h('select', { 'aria-label': 'Scaling', onchange: paint }, [['fill', 'Fill, cut the edges'], ['fit', 'Fit, black borders']]
    .map(([v, t]) => h('option', { value: v }, t)));
  const captionIn = h('input', { placeholder: 'Text on the picture', maxlength: 40, 'aria-label': 'Text on the picture', oninput: paint });
  const modeIn = h('select', { 'aria-label': 'SSTV mode', onchange: () => app.link && app.run(async () => {
    await app.link.configSet('sstv_tx_mode', modeIn.value);
    app.toast(`SSTV TX mode: ${modeIn.selectedOptions[0].text}`);
  }) });
  const drop = h('div', { class: 'drop' }, 'Drop a picture here, or ', h('button', { onclick: async () => { const [f] = await pickFiles('image/*'); if (f) open(f); } }, 'choose one...'));
  dropZone(drop, ([f]) => f && open(f));
  const sendBtn = h('button', { class: 'tx', disabled: true, onclick: transmit }, 'Send over SSTV...');
  const sending = h('div', {}, drop, h('div', { class: 'card' }, canvas,
    h('div', { class: 'row' }, fitIn, captionIn), h('div', { class: 'row' }, h('label', {}, 'Mode'), modeIn), h('div', { class: 'row' }, sendBtn)),
  h('p', { class: 'muted' }, 'A picture takes 36 seconds to 5 minutes by its mode, transmitting all the time. The radio must be in FM or SSTV.'));

  async function open(file) {
    await app.run(async () => {
      try { place(await createImageBitmap(file)); } catch (e) { throw new Error(`${file.name} is not a picture this browser reads`); }
    });
  }
  function place(image) { source = image; paint(); }
  function paint() {
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, TX_WIDTH, TX_HEIGHT);
    sendBtn.disabled = !source || !app.link;
    if (!source) return;
    const scale = Math[fitIn.value === 'fit' ? 'min' : 'max'](TX_WIDTH / source.width, TX_HEIGHT / source.height);
    const w = source.width * scale, ht = source.height * scale;
    ctx.imageSmoothingQuality = 'high';
    ctx.drawImage(source, (TX_WIDTH - w) / 2, (TX_HEIGHT - ht) / 2, w, ht);
    if (captionIn.value) {
      ctx.font = 'bold 24px system-ui, sans-serif';
      ctx.textAlign = 'center';
      ctx.lineWidth = 5; ctx.lineJoin = 'round'; ctx.strokeStyle = '#000'; ctx.fillStyle = '#fff';
      ctx.strokeText(captionIn.value, TX_WIDTH / 2, TX_HEIGHT - 14, TX_WIDTH - 10);
      ctx.fillText(captionIn.value, TX_WIDTH / 2, TX_HEIGHT - 14, TX_WIDTH - 10);
    }
  }
  async function readMode() {
    if (!app.link) return;
    await app.run(async () => {
      const item = (await readSettings(app.link)).sstv_tx_mode;
      modeIn.disabled = !item;
      modeIn.replaceChildren(...(item?.choices || []).map((c) => h('option', { value: String(c.value) }, c.label)));
      if (item) modeIn.value = item.value;
    });
  }
  async function transmit() {
    const copy = pictureCanvas({ width: TX_WIDTH, height: TX_HEIGHT, data: ctx.getImageData(0, 0, TX_WIDTH, TX_HEIGHT).data });
    if (!await app.confirmTx('Send this picture?', [['Picture', copy], ['SSTV mode', modeIn.selectedOptions[0]?.text || 'as set on the radio']], 'SSTV')) return;
    await app.run(async () => {
      sendBtn.disabled = true;
      await app.link.fsStore(TX_PATH, bmpBytes(copy.getContext('2d').getImageData(0, 0, TX_WIDTH, TX_HEIGHT).data, TX_WIDTH, TX_HEIGHT));
      await app.link.sstvSend(TX_PATH);
      app.toast('The radio sends the picture.');
    });
    paint();
  }

  const shown = { saved: list, receiving: () => readLive(false), send: readMode };
  const tabs = parts([{ id: 'saved', title: 'On the radio', el: saved }, { id: 'receiving', title: 'Receiving', el: receiving },
    { id: 'send', title: 'Send', el: sending }], (which) => { if (app.link) shown[which](); });
  root.append(h('h2', {}, 'Pictures'), tabs.bar, saved, receiving, sending);
  paint();

  app.on('connect', (link) => link.on(EVT.SSTV, (p) => {
    // Begin and end of a picture: byte 0 is the kind
    if (p[0] === 1) app.toast(`SSTV picture received: ${textOf(p.subarray(9, 17)).replace(/\0.*$/s, '')}`);
    if (visible && tabs.current === 'receiving') readLive(p[0] === 1);
    else if (visible && tabs.current === 'saved' && p[0] === 1) setTimeout(list, 1500);
  }));
  app.on('disconnect', () => { round++; clear(gallery); shownPicture = null; paint(); });
  return {
    show() {
      visible = true;
      paint();
      if (app.link) shown[tabs.current]();
      timer = setInterval(() => { if (tabs.current === 'receiving') readLive(false); }, 1000);
    },
    hide() { visible = false; clearInterval(timer); },
  };
}
