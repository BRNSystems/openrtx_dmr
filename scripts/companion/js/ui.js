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
  const url = URL.createObjectURL(new Blob([data], { type }));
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
