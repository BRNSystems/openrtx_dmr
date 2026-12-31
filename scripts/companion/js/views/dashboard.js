// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import { MODES, MODE_NAMES } from '../hostlink.js';
import { hasWebSerial } from '../transport.js';
import { h, clear, mhz } from '../ui.js';

export const id = 'dashboard';
export const title = 'Status';

const OPS = { 0: 'off', 1: 'RX', 2: 'TX' };
const POWERS = [10, 25, 50, 250, 500, 750, 1000, 2000, 3000, 5000, 10000];

export function init(root, app) {
  const connect = h('div', { class: 'card' });
  const live = h('div', { hidden: true });
  root.append(h('h2', {}, 'Radio'), connect, live);

  const f = {};
  const field = (name, el) => { f[name] = el; return el; };
  const rssiMeter = h('div', { class: 'meter' }, field('rssiBar', h('i')));

  live.append(
    h('div', { class: 'grid' },
      h('div', { class: 'card' },
        h('div', { class: 'muted' }, 'Mode'),
        field('mode', h('div', { class: 'big' }, '-')),
        h('div', { class: 'muted' }, field('op', h('span', {}, '-')))),
      h('div', { class: 'card' },
        h('div', { class: 'muted' }, 'RX frequency, MHz'),
        field('rx', h('div', { class: 'big' }, '-')),
        h('div', { class: 'muted' }, 'TX ', field('tx', h('span', {}, '-')))),
      h('div', { class: 'card' },
        h('div', { class: 'muted' }, 'RSSI'),
        field('rssi', h('div', { class: 'big' }, '-')),
        rssiMeter,
        h('div', { class: 'muted' }, 'squelch ', field('squelch', h('span', {}, '-'))))),
    h('div', { class: 'card' }, h('dl', { class: 'kv' },
      h('dt', {}, 'Power'), field('power', h('dd')),
      h('dt', {}, 'Bandwidth'), field('bw', h('dd')),
      h('dt', {}, 'DMR'), field('dmr', h('dd')),
      h('dt', {}, 'Call'), field('call', h('dd')))),
    h('h3', {}, 'Change'),
    h('div', { class: 'card' },
      h('div', { class: 'row' }, h('label', {}, 'Frequency'),
        field('freqIn', h('input', { type: 'number', step: '0.00625', placeholder: 'MHz' })),
        field('txIn', h('input', { type: 'number', step: '0.00625', placeholder: 'TX MHz (optional)' })),
        h('button', { onclick: () => app.run(async () => {
          const rx = Math.round(parseFloat(f.freqIn.value) * 1e6);
          const tx = f.txIn.value ? Math.round(parseFloat(f.txIn.value) * 1e6) : 0;
          await app.link.setFreq(rx, tx);
          app.toast('Frequency set');
        }) }, 'Set')),
      h('div', { class: 'row' }, h('label', {}, 'Mode'),
        field('modeSel', h('select', {}, Object.keys(MODES).map((m) => h('option', { value: m }, m.toUpperCase())))),
        h('button', { onclick: () => app.run(async () => {
          await app.link.setMode(f.modeSel.value);
          app.toast('Mode set');
        }) }, 'Set')),
      h('div', { class: 'row' }, h('label', {}, 'Power'),
        field('powerSel', h('select', {}, POWERS.map((p) => h('option', { value: p }, p >= 1000 ? `${p / 1000} W` : `${p} mW`)))),
        h('button', { onclick: () => app.run(async () => {
          await app.link.setPower(parseInt(f.powerSel.value, 10));
          app.toast('Power set');
        }) }, 'Set')),
      h('div', { class: 'row' }, h('label', {}, 'Bandwidth'),
        field('bwSel', h('select', {}, h('option', { value: '0' }, '12.5 kHz'), h('option', { value: '1' }, '25 kHz'))),
        h('button', { onclick: () => app.run(async () => {
          await app.link.setBandwidth(f.bwSel.value === '1');
          app.toast('Bandwidth set');
        }) }, 'Set')),
      h('div', { class: 'row' }, h('label', {}, 'Squelch'),
        field('sqIn', h('input', { type: 'number', min: -127, max: -61, placeholder: 'dBm' })),
        h('button', { onclick: () => app.run(async () => {
          await app.link.setSquelch(parseInt(f.sqIn.value, 10));
          app.toast('Squelch set');
        }) }, 'Set'))),
    h('div', { class: 'row' },
      h('button', { onclick: () => app.disconnect() }, 'Disconnect')));

  // -- Channel, repeater shift, M17 ----------------------------------------------------
  const channelIn = h('input', { type: 'number', min: 1, 'aria-label': 'Channel number', placeholder: 'number' });
  const shiftIn = h('select', { 'aria-label': 'Repeater shift' }, ['simplex', '+', '-'].map((t, i) => h('option', { value: i }, t)));
  const offsetIn = h('input', { type: 'number', step: '0.1', min: 0, 'aria-label': 'Offset, MHz' });
  const shiftNote = h('span', { class: 'muted' });
  const m17Body = h('div'), m17Dest = h('input', { maxlength: 9, 'aria-label': 'M17 destination', placeholder: 'callsign, empty: all' });
  const m17Reflector = h('input', { maxlength: 9, placeholder: 'M17-XXX', 'aria-label': 'Reflector' });
  const m17Module = h('input', { maxlength: 1, size: 2, value: 'A', 'aria-label': 'Module' });
  const m17When = h('select', { 'aria-label': 'When' }, h('option', { value: 0 }, 'with the next PTT'), h('option', { value: 1 }, 'now'));
  const m17Card = h('div', { class: 'card', hidden: true }, h('h3', {}, 'M17'), m17Body,
    h('div', { class: 'row' }, h('label', {}, 'Talk to'), m17Dest, set(() => app.link.m17Dest(m17Dest.value.trim().toUpperCase()), 'Destination set')),
    h('div', { class: 'row' }, h('label', {}, 'Reflector'), m17Reflector, m17Module, m17When,
      ['Link', 'Unlink', 'Info', 'Echo'].map((t, i) => h('button', { onclick: () => m17Command(i, t) }, t))),
    h('div', { class: 'row' }, h('label', {}, 'Bit errors'), set(() => app.link.m17Bert(1), 'Counting', 'Count received'),
      set(() => app.link.m17Bert(0), 'Stopped', 'Stop'), set(() => app.link.m17BertClear(), 'Cleared', 'Clear')));
  live.append(m17Card);
  f.sqIn.closest('.card').append(
    h('div', { class: 'row' }, h('label', {}, 'Channel'), channelIn, set(() => app.link.channel(Number(channelIn.value)), 'Channel set', 'Go')),
    h('div', { class: 'row' }, h('label', {}, 'Repeater'), shiftIn, offsetIn, 'MHz',
      set(async () => { await app.link.setShift(Number(shiftIn.value), Math.round(Number(offsetIn.value) * 1e6)); await readShift(); }, 'Shift set'), shiftNote));

  function set(fn, done, label = 'Set') {
    return h('button', { onclick: () => app.link && app.run(async () => { await fn(); app.toast(done); }) }, label);
  }
  async function readShift() {
    try {
      const s = await app.link.shiftState();
      shiftIn.value = String(s.direction);
      offsetIn.value = String((s.offset || s.usual) / 1e6);
      shiftNote.textContent = s.usual ? `usual here: ${s.usual / 1e6} MHz` : '';
    } catch (e) { shiftNote.textContent = e.message; }
  }
  async function m17Command(command, name) {
    const now = m17When.value === '1', target = m17Reflector.value.trim().toUpperCase(), module = m17Module.value.trim().toUpperCase();
    if (now && !await app.confirmTx(`Send the command ${name}?`, [['To', target || 'the destination set'], ...(command === 0 ? [['Module', module]] : [])], 'M17')) return;
    await app.run(async () => {
      await app.link.m17Command(command, now ? 1 : 0, module, target);
      app.toast(now ? 'Sent' : 'Goes out with the next PTT');
    });
  }
  let m17Busy = false;
  async function paintM17(on) {
    m17Card.hidden = !on;
    if (!on || m17Busy || app.current !== 'dashboard') return;
    m17Busy = true;
    try {
      const s = await app.link.m17Status();
      m17Body.replaceChildren(h('dl', { class: 'kv' }, h('dt', {}, 'Destination'), h('dd', {}, s.dest || 'all'), h('dt', {}, 'Heard'), h('dd', {}, s.heard || '-'),
        ...(s.bert ? [h('dt', {}, 'Bit errors'), h('dd', {}, s.bits ? `${s.errors} of ${s.bits}, ${(s.errors / s.bits * 100).toFixed(3)} %` : (s.locked ? 'locked' : 'no signal'))] : [])));
    } catch (e) { m17Body.replaceChildren(e.message); }
    m17Busy = false;
  }

  let seeded = false;

  function paintConnect() {
    clear(connect);
    if (app.link) {
      connect.hidden = true;
      return;
    }
    connect.hidden = false;
    connect.append(
      h('p', {}, 'Connect to the radio over USB: its serial port, or with the bridge also its network.'),
      h('div', { class: 'row' },
        hasWebSerial()
          ? h('button', { class: 'primary', onclick: () => app.connectSerial() }, 'Connect with Web Serial')
          : h('span', { class: 'warn' }, 'This browser has no Web Serial (use Chrome or Edge, or the bridge below).'),
        app.bridge
          ? h('button', { onclick: () => app.connectBridge() }, `Connect through the bridge (${app.bridge.port})`)
          : null),
      h('p', { class: 'muted' }, 'Without Web Serial, run ',
        h('code', {}, 'scripts/rtxctl.py serve'), ' and open the address it prints.'));
  }

  function paint(st) {
    if (!st) return;
    f.mode.textContent = MODE_NAMES[st.mode] ?? st.mode;
    f.op.textContent = OPS[st.op] ?? '?';
    f.rx.textContent = mhz(st.rx) + (st.converter
      ? ` (tuned; shown ${mhz(st.rx + st.converter)})` : '');
    f.tx.textContent = mhz(st.tx) + ' MHz';
    f.rssi.textContent = `${st.rssi} dBm`;
    const pct = Math.max(0, Math.min(100, (st.rssi + 127) / 66 * 100));
    f.rssiBar.style.width = pct + '%';
    rssiMeter.classList.toggle('hot', st.op === 2);
    f.squelch.textContent = st.squelch === undefined ? 'n/a' : `${st.squelch} dBm`;
    f.power.textContent = `${st.power} mW`;
    f.bw.textContent = st.bandwidth ? '25 kHz' : '12.5 kHz';
    f.dmr.textContent = (st.dmr_id || st.cc || st.ts) ?
      `ID ${st.dmr_id}, CC${st.cc} TS${st.ts}, to ${st.dst}` : '-';
    f.call.textContent = st.call ? `from ${st.caller}` : '-';
    paintM17(st.mode === MODES.m17);
    if (!seeded) {
      seeded = true;
      readShift();
      f.freqIn.value = (st.rx / 1e6).toFixed(5);
      f.modeSel.value = (MODE_NAMES[st.mode] || 'FM').toLowerCase();
      f.bwSel.value = String(st.bandwidth);
      if (st.squelch !== undefined) f.sqIn.value = st.squelch;
      const near = POWERS.reduce((a, b) => (Math.abs(b - st.power) < Math.abs(a - st.power) ? b : a));
      f.powerSel.value = near;
    }
  }

  app.on('status', paint);
  app.on('bridge', paintConnect);
  app.on('connect', () => { seeded = false; live.hidden = false; paintConnect(); });
  app.on('disconnect', () => { live.hidden = true; paintConnect(); });
  paintConnect();
}
