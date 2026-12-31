// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

/** Create an element: h('button', {class: 'primary', onclick}, 'Text'). */
export function h(tag, attrs = {}, ...children) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
    else if (k === 'class') el.className = v;
    else if (k === 'value') el.value = v;
    else if (k in el && typeof v !== 'string') el[k] = v;
    else el.setAttribute(k, v === true ? '' : v);
  }
  for (const c of children.flat()) {
    if (c === null || c === undefined || c === false) continue;
    el.append(c instanceof Node ? c : document.createTextNode(String(c)));
  }
  return el;
}

export function clear(el) { while (el.firstChild) el.firstChild.remove(); return el; }

export function download(name, data, type = 'application/octet-stream') {
  const url = URL.createObjectURL(new Blob(Array.isArray(data) ? data : [data], { type }));
  const a = h('a', { href: url, download: name });
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
}

export function pickFiles(accept = '', multiple = false) {
  return new Promise((resolve) => {
    const input = h('input', { type: 'file', accept, multiple });
    input.onchange = () => resolve([...input.files]);
    input.click();
  });
}

export const mhz = (hz) => (hz / 1e6).toFixed(5);
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

export function bytesText(n) {
  if (n < 1024) return `${n} B`;
  if (n < 1048576) return `${(n / 1024).toFixed(1)} kB`;
  return `${(n / 1048576).toFixed(1)} MB`;
}

/** Make a drop target call fn(files). */
export function dropZone(el, fn) {
  el.addEventListener('dragover', (e) => { e.preventDefault(); el.classList.add('over'); });
  el.addEventListener('dragleave', () => el.classList.remove('over'));
  el.addEventListener('drop', (e) => {
    e.preventDefault();
    el.classList.remove('over');
    fn([...e.dataTransfer.files]);
  });
}

/** 16 bit mono WAV from Float32 or Int16 samples. */
export function wavBytes(samples, rate) {
  const n = samples.length;
  const out = new DataView(new ArrayBuffer(44 + 2 * n));
  const str = (o, s) => [...s].forEach((c, i) => out.setUint8(o + i, c.charCodeAt(0)));
  str(0, 'RIFF'); out.setUint32(4, 36 + 2 * n, true); str(8, 'WAVE');
  str(12, 'fmt '); out.setUint32(16, 16, true); out.setUint16(20, 1, true);
  out.setUint16(22, 1, true); out.setUint32(24, rate, true);
  out.setUint32(28, rate * 2, true); out.setUint16(32, 2, true); out.setUint16(34, 16, true);
  str(36, 'data'); out.setUint32(40, 2 * n, true);
  const isFloat = samples instanceof Float32Array;
  for (let i = 0; i < n; i++) {
    const v = isFloat ? Math.max(-1, Math.min(1, samples[i])) * 32767 : samples[i];
    out.setInt16(44 + 2 * i, Math.round(v), true);
  }
  return new Uint8Array(out.buffer);
}

/**
 * Ask in a dialog: a title, paragraphs or elements, the label of the button.
 * Resolves true only for that button.
 */
export function ask(title, content, ok = 'OK', danger = false) {
  return new Promise((resolve) => {
    const dialog = h('dialog', { 'aria-label': title },
      h('h2', {}, title),
      [content].flat().map((c) => (c instanceof Node ? c : h('p', {}, c))),
      h('div', { class: 'row end' },
        h('button', { onclick: () => dialog.close('') }, 'Cancel'),
        h('button', { class: danger ? 'tx' : 'primary', onclick: () => dialog.close('ok') }, ok)));
    dialog.addEventListener('close', () => { dialog.remove(); resolve(dialog.returnValue === 'ok'); });
    document.body.append(dialog);
    dialog.showModal();
  });
}

/** A definition list of [name, value] pairs. */
export function pairs(list) {
  return h('dl', { class: 'kv' }, list.map(([k, v]) => [h('dt', {}, k), h('dd', {}, v)]).flat());
}

/** A table of rows of cells, read only; a cell may be an element. */
export function dataTable(head, rows, empty = 'Nothing yet.') {
  if (!rows.length) return h('p', { class: 'muted' }, empty);
  return h('div', { class: 'scroll' }, h('table', {},
    h('thead', {}, h('tr', {}, head.map((c) => h('th', { scope: 'col' }, c)))),
    h('tbody', {}, rows.map((r) => h('tr', {}, r.map((c) => h('td', String(c ?? '').length <= 20 ? { class: 'short' } : {}, c)))))));
}

/** Buttons that choose one of several parts: [{id, title, el}]. */
export function parts(list, onShow) {
  const bar = h('div', { class: 'parts', role: 'group' });
  const select = (id) => {
    list.forEach((p, i) => {
      p.el.hidden = p.id !== id;
      bar.children[i].setAttribute('aria-pressed', String(p.id === id));
    });
    api.current = id;
    onShow?.(id);
  };
  const api = { bar, select, current: list[0].id };
  for (const p of list) bar.append(h('button', { onclick: () => select(p.id) }, p.title));
  list.forEach((p, i) => { p.el.hidden = i > 0; bar.children[i].setAttribute('aria-pressed', String(i === 0)); });
  return api;
}

/** Draw {width, height, data} RGBA on a new canvas. */
export function pictureCanvas(picture) {
  const canvas = h('canvas', { width: picture.width, height: picture.height, class: 'picture' });
  canvas.getContext('2d').putImageData(new ImageData(picture.data, picture.width, picture.height), 0, 0);
  return canvas;
}

/** A number with its noun: 1 file, 2 files. */
export const many = (n, noun) => `${n} ${noun}${n === 1 ? '' : 's'}`;
export const ago = (seconds) => (seconds < 90 ? `${Math.round(seconds)} s` :
  (seconds < 5400 ? `${Math.round(seconds / 60)} min` : `${(seconds / 3600).toFixed(1)} h`));
export const twoDigits = (n) => String(n).padStart(2, '0');
/** A date and time of this PC, or in UTC, without a locale's surprises. */
export function when(date, utc = false) {
  if (!date) return '';
  const d = utc ? date : new Date(date.getTime() - date.getTimezoneOffset() * 60000);
  return d.toISOString().slice(0, 16).replace('T', ' ');
}

/**
 * The place of this station, kept in this browser: a field, and place() giving
 * {lat, lon} or null. fromRadio() fills an empty field.
 */
export function placeField(parse, onChange) {
  let saved = '';
  try { saved = localStorage.getItem('place') || ''; } catch (e) { /* private */ }
  const input = h('input', { value: saved, placeholder: 'JO70FC or 50.08 14.42', 'aria-label': 'Own place',
    title: 'Locator, or latitude and longitude. Kept in this browser only.', onchange: changed });
  function changed() {
    input.classList.toggle('bad', !!input.value.trim() && !parse(input.value));
    try { localStorage.setItem('place', input.value); } catch (e) { /* private */ }
    onChange();
  }
  return { input, place: () => parse(input.value), set(text) { input.value = text; changed(); } };
}
