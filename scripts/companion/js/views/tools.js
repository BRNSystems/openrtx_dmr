// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Event log, last heard, trace, memory and the band scope.

import {
  EVT, MODE_NAMES, LOG_KINDS, logTime, parseSweep, parseLogRecords, pack, unpack,
} from '../hostlink.js';
import { h, clear, mhz, bytesText } from '../ui.js';

export const id = 'tools';
export const title = 'Log & scope';

export function init(root, app) {
  const events = h('pre', { class: 'log' }, '');
  const heard = h('pre', { class: 'log' }, '');
  const diag = h('pre', { class: 'log' }, '');
  const consoleText = h('pre', { class: 'log' }, '');
  const scopeCanvas = h('canvas', { width: 640, height: 160 });
  const waterfall = h('canvas', { width: 640, height: 200 });
  const scopeInfo = h('span', { class: 'muted' });
  const centerIn = h('input', { type: 'number', step: '0.00625', placeholder: 'center MHz (blank: radio\'s)' });
  let scopeOn = false;
  let live = null;

  const recText = (r) => {
    let t = `${logTime(r.time)} ${(LOG_KINDS[r.kind] || '?').padEnd(3)} ${(MODE_NAMES[r.mode] || '?').padEnd(6)} ` +
      `${mhz(r.freq).padStart(10)} ${(r.length / 10).toFixed(1).padStart(6)} s`;
    if (r.kind === 1) t += ` ${r.extra * 50} mW`;
    else if (r.kind === 2) t += ` ${r.rssi} dBm`;
    if (r.src || r.dst) t += ` ${r.src || '-'} > ${r.dst || '-'}`;
    return t;
  };

  root.append(h('h2', {}, 'Log, diagnostics and band scope'),
    h('h3', {}, 'Event log'),
    h('div', { class: 'row' },
      h('button', { onclick: loadEvents }, 'Read newest'),
      h('button', { onclick: () => toggleLive() }, 'Live on/off')),
    events,
    h('h3', {}, 'Last heard'),
    h('div', { class: 'row' }, h('button', { onclick: loadHeard }, 'Read')),
    heard,
    h('h3', {}, 'Memory, stacks, trace'),
    h('div', { class: 'row' },
      h('button', { onclick: loadMemory }, 'Memory and stacks'),
      h('button', { onclick: () => app.run(async () => { diag.textContent = await app.link.crash(); }) }, 'Crash report'),
      h('button', { onclick: () => app.run(async () => { diag.textContent = (await app.link.trace()) || '(empty)'; }) }, 'Trace')),
    diag,
    h('h3', {}, 'Band scope'),
    h('div', { class: 'row' }, centerIn,
      h('button', { class: 'primary', onclick: startScope }, 'Start'),
      h('button', { onclick: stopScope }, 'Stop'), scopeInfo),
    h('div', { class: 'card' }, scopeCanvas, waterfall),
    h('h3', {}, 'Radio debug text'),
    consoleText);

  async function loadEvents() {
    await app.run(async () => {
      const info = await app.link.logInfo();
      const first = Math.max(0, info.count - 15);
      const recs = await app.link.logRecords(first, 15);
      events.textContent = `${info.count} records, log ${info.on ? 'on' : 'off'}\n` +
        recs.map(recText).reverse().join('\n');
    });
  }

  async function loadHeard() {
    await app.run(async () => {
      const recs = await app.link.lastHeard();
      heard.textContent = recs.map((r) =>
        `${r.src.padEnd(9)} ${(MODE_NAMES[r.mode] || '?').padEnd(6)} ${logTime(r.time)}`).join('\n') || '(none)';
    });
  }

  async function toggleLive() {
    if (!app.link) return;
    live = !live;
    await app.run(() => app.link.logEvents(live));
    app.toast(`Live events ${live ? 'on' : 'off'}`);
  }

  async function loadMemory() {
    await app.run(async () => {
      const m = await app.link.memory();
      let t = m.size ? `heap ${bytesText(m.size)}, free ${bytesText(m.free)} now, ${bytesText(m.lowest)} at the lowest\npeak use ${bytesText(m.size - m.lowest)}\n`
        : 'this platform does not count its heap\n';
      const st = await app.link.stacks();
      t += st.length ? `\n${'thread'.padEnd(10)} ${'size'.padStart(6)} ${'peak'.padStart(6)} ${'free'.padStart(6)}\n` +
        st.map((s) => `${s.name.padEnd(10)} ${String(s.size).padStart(6)} ${String(s.size - s.free).padStart(6)} ${String(s.free).padStart(6)}`).join('\n')
        : '\nthis platform does not profile its stacks';
      diag.textContent = t;
    });
  }

  // -- Scope ----------------------------------------------------------------------

  async function startScope() {
    await app.run(async () => {
      const center = centerIn.value ? Math.round(parseFloat(centerIn.value) * 1e6) : 0;
      await app.link.scope('start', pack('I', center));
      await app.link.scope('events', pack('BH', 1, 0));
      scopeOn = true;
    });
  }

  async function stopScope() {
    scopeOn = false;
    if (!app.link) return;
    await app.run(async () => {
      await app.link.scope('events', pack('BH', 0, 0));
      await app.link.scope('stop');
    });
  }

  function drawSweep(p) {
    const s = parseSweep(p);
    const w = scopeCanvas.width, ht = scopeCanvas.height;
    const ctx = scopeCanvas.getContext('2d');
    const css = getComputedStyle(document.body);
    ctx.fillStyle = css.getPropertyValue('--field');
    ctx.fillRect(0, 0, w, ht);
    ctx.strokeStyle = css.getPropertyValue('--line');
    ctx.fillStyle = css.getPropertyValue('--muted');
    ctx.font = '11px monospace';
    for (let db = -120; db <= -40; db += 20) {
      const y = ht - ((db + 127) / 87) * ht;
      ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke();
      ctx.fillText(`${db}`, 2, y - 2);
    }
    const bw = w / s.levels.length;
    ctx.fillStyle = css.getPropertyValue('--accent');
    s.levels.forEach((v, i) => {
      if (v === null) return;
      const y = ht - Math.max(0, Math.min(1, (v + 127) / 87)) * ht;
      ctx.fillRect(i * bw, y, Math.max(1, bw - 1), ht - y);
    });
    // waterfall: scroll down one row, newest on top
    const wf = waterfall.getContext('2d');
    wf.drawImage(waterfall, 0, 1);
    s.levels.forEach((v, i) => {
      const t = v === null ? 0 : Math.max(0, Math.min(1, (v + 127) / 87));
      wf.fillStyle = `hsl(${240 - t * 240}, 90%, ${12 + t * 45}%)`;
      wf.fillRect(i * bw, 0, Math.ceil(bw), 1);
    });
    scopeInfo.textContent = `${mhz(s.first)} - ${mhz(s.freqs[s.freqs.length - 1])} MHz, step ${s.step / 1000} kHz, sweep ${s.seq}`;
  }

  app.on('connect', (link) => {
    link.on(EVT.SCOPE, drawSweep);
    link.on(EVT.LOG, (p) => {
      const [appended] = unpack('I', p);
      void appended;
      events.textContent = recText(parseLogRecordsOne(p)) + '\n' + events.textContent;
    });
    link.onText = (t) => { consoleText.textContent = (consoleText.textContent + t).slice(-20000); };
  });
  app.on('disconnect', () => { scopeOn = false; live = null; });
  return {
    hide() { if (scopeOn) stopScope(); },
  };
}

function parseLogRecordsOne(p) {
  const rec = new Uint8Array(1 + 32);
  rec[0] = 1;
  rec.set(p.subarray(4, 36), 1);
  return parseLogRecords(rec)[0];
}
