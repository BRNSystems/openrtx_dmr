// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import { EVT, EVENTS, decodeScreen, rgb565 } from '../hostlink.js';
import { h, download } from '../ui.js';

export const id = 'screen';
export const title = 'Screen';

const PAD = [['1', '2', '3'], ['4', '5', '6'], ['7', '8', '9'], ['star', '0', 'hash']];
const LABEL = { star: '*', hash: '#', moni: 'MONI', enter: 'OK', esc: 'Esc',
  volup: 'Vol+', voldown: 'Vol-',
  up: '\u2191', down: '\u2193', left: '\u2190', right: '\u2192' };
const SHORTCUTS = {
  '*': 'star', '#': 'hash', Enter: 'enter', Escape: 'esc', Backspace: 'esc',
  ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right',
  m: 'moni', F1: 'f1', F2: 'f2', F3: 'f3', F4: 'f4', F5: 'f5', F6: 'f6',
  '+': 'volup', '-': 'voldown',
};

export function init(root, app) {
  const canvas = h('canvas', { id: 'screen', width: 160, height: 128 });
  const ctx = canvas.getContext('2d');
  let image = null;
  let visible = false;

  function press(name, long) {
    if (!app.link) return;
    app.run(() => app.link.press(name, long));
  }
  const key = (name) => h('button', {
    onclick: (e) => press(name, e.shiftKey),
    title: `${name}. Shift-click: long press`, 'aria-label': name,
  }, LABEL[name] || name.toUpperCase());

  root.append(
    h('h2', {}, 'Screen mirror'),
    h('div', { class: 'screen-wrap' },
      canvas,
      h('div', { class: 'keys' },
        h('div', { class: 'dpad' },
          h('span'), key('up'), h('span'),
          key('left'), key('enter'), key('right'),
          h('span'), key('down'), h('span')),
        h('div', { class: 'row' }, key('esc'), key('moni'), key('volup'), key('voldown')),
        h('div', { class: 'keypad' }, PAD.flat().map(key)),
        h('div', { class: 'row' }, ['f1', 'f2', 'f3', 'f4', 'f5', 'f6'].map(key)),
        h('p', { class: 'muted' },
          'Keyboard: digits * # Enter Esc arrows F1-F6 m + -. Hold Shift for a long press.'),
        h('p', { class: 'warn' },
          'These are the keys of the radio itself: what they start there can transmit, also without "Allow transmit".'),
        h('div', { class: 'row' },
          h('button', { onclick: () => app.run(() => app.link.requestScreen()) }, 'Redraw'),
          h('button', { onclick: () => canvas.toBlob((b) => download('openrtx-screen.png', b, 'image/png')) },
            'Save PNG')))));

  function draw(p) {
    const s = decodeScreen(p);
    if (!image || image.width !== s.width || image.height !== s.height) {
      canvas.width = s.width;
      canvas.height = s.height;
      image = ctx.createImageData(s.width, s.height);
    }
    for (const row of s.rows) {
      for (let x = 0; x < s.width; x++) {
        const o = (row.y * s.width + x) * 4;
        if (s.fmt === 1) {
          const c = row.pixels[x] ? 0 : 0xc8;
          image.data[o] = c; image.data[o + 1] = row.pixels[x] ? 0 : 0xd8;
          image.data[o + 2] = row.pixels[x] ? 0 : 0xc0;
        } else {
          [image.data[o], image.data[o + 1], image.data[o + 2]] = rgb565(row.pixels[x]);
        }
        image.data[o + 3] = 255;
      }
    }
    ctx.putImageData(image, 0, 0);
  }

  app.on('connect', (link) => {
    link.on(EVT.SCREEN, draw);
  });

  document.addEventListener('keydown', (e) => {
    if (!visible || e.ctrlKey || e.metaKey || e.altKey) return;
    const focused = document.activeElement;
    if (/^(INPUT|TEXTAREA|SELECT)$/.test(focused?.tagName) || focused?.closest('#tabs, header, dialog')) return;
    if (focused?.tagName === 'BUTTON' && (e.key === 'Enter' || e.key === ' ')) return;
    // Shift and a digit gives another character, so by the key's place
    const digit = /^(?:Digit|Numpad)([0-9])$/.exec(e.code);
    const name = SHORTCUTS[e.key] || (/^[0-9]$/.test(e.key) ? e.key : digit?.[1]);
    if (!name) return;
    e.preventDefault();
    // * and # need Shift on many keyboards: that is no long press
    if (!e.repeat) press(name, e.shiftKey && !['*', '#'].includes(e.key));
  });

  return {
    show() { visible = true; app.wantEvents('screen', EVENTS.SCREEN); },
    hide() { visible = false; app.wantEvents('screen', 0); },
  };
}
