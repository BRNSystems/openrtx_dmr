// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Receiving: band scope, scan, dual watch, fox hunt, signal over time.

import { EVT, EVENTS, MODE_NAMES, pack, parseSweep, parseScanStatus, parseDualStatus, parseCsv, textOf } from '../hostlink.js';
import { heat, lineChart } from '../charts.js';
import { kmText, compass } from '../places.js';
import { h, dataTable, mhz, pairs, parts } from '../ui.js';

export const id = 'receive';
export const title = 'Receive';

const HISTORY = 600;        // Levels kept, at the pace of the status
const FALL_ROWS = 120;

const clock = (ms) => new Date(ms).toTimeString().slice(0, 8);

export function init(root, app) {
  let visible = false, timer = null;

  // -- Band scope ----------------------------------------------------------------------
  let scopeOn = false, sweep = null, rows = [];
  const centerIn = h('input', { type: 'number', step: 'any', placeholder: 'MHz, empty: the channel\'s', 'aria-label': 'Center frequency, MHz' });
  const scopeInfo = h('span', { class: 'muted' });
  const scopeChart = lineChart({ height: 220, yMin: -127, yMax: -60, xText: (v) => (v / 1e6).toFixed(3), yText: (v) => `${v}`, label: 'Level by frequency, dBm' });
  const fall = h('canvas', { class: 'chart fall', hidden: true, role: 'img', 'aria-label': 'Levels over time, the newest on top', title: 'Click to listen there' });
  const scope = h('div', {},
    h('div', { class: 'row' }, centerIn, h('button', { class: 'primary', onclick: startScope }, 'Start'),
      h('button', { onclick: stopScope }, 'Stop'), h('button', { onclick: strongest }, 'Listen to the strongest'), scopeInfo),
    h('p', { class: 'muted' }, 'Level in dBm by frequency in MHz; below, the last sweeps. Click there to listen.'),
    h('div', { class: 'card' }, scopeChart.box, fall));

  async function startScope() {
    if (!app.link) return;
    await app.run(async () => {
      await app.link.scope('start', pack('I', centerIn.value ? Math.round(parseFloat(centerIn.value) * 1e6) : 0));
      await app.link.scope('events', pack('BH', 1, 0));
      scopeOn = true;
      rows = [];
    });
  }
  async function stopScope() {
    if (!scopeOn) return;
    scopeOn = false;
    if (!app.link) return;
    await app.run(async () => {
      await app.link.scope('events', pack('BH', 0, 0));
      await app.link.scope('stop');
    });
  }
  function drawSweep(p) {
    const s = parseSweep(p);
    // Another span: the old rows would be at wrong frequencies
    if (!sweep || sweep.first !== s.first || sweep.levels.length !== s.levels.length) rows = [];
    sweep = s;
    rows.unshift(s.levels);
    rows.length = Math.min(rows.length, FALL_ROWS);
    if (!visible) return;
    scopeChart.set({ x: s.freqs, series: [{ name: 'Level', values: s.levels }] });
    fall.hidden = false;
    fall.width = s.levels.length;
    fall.height = FALL_ROWS;
    const ctx = fall.getContext('2d'), colors = heat();
    rows.forEach((levels, y) => levels.forEach((v, x) => {
      ctx.fillStyle = colors[v === null ? 0 : Math.max(0, Math.min(63, Math.round((v + 127) / 67 * 63)))];
      ctx.fillRect(x, y, 1, 1);
    }));
    scopeInfo.textContent = `${mhz(s.freqs[0])} to ${mhz(s.freqs[s.freqs.length - 1])} MHz, steps of ${s.step / 1000} kHz`;
  }
  const listenTo = (freq) => app.run(async () => { await app.link.scope('listen', pack('I', freq)); app.toast(`Listening on ${mhz(freq)} MHz`); });
  fall.addEventListener('click', (e) => {
    if (!sweep || !app.link) return;
    const b = fall.getBoundingClientRect();
    listenTo(sweep.freqs[Math.min(sweep.freqs.length - 1, Math.floor((e.clientX - b.left) / b.width * sweep.freqs.length))]);
  });
  function strongest() {
    if (!sweep || !app.link) return;
    listenTo(sweep.freqs[sweep.levels.reduce((best, v, i) => ((v ?? -999) > (sweep.levels[best] ?? -999) ? i : best), 0)]);
  }

  // -- Scan and dual watch ------------------------------------------------------------------
  const scanBody = h('div'), dualBody = h('div'), scanLog = [], scanLogBody = h('div');
  const fromIn = h('input', { type: 'number', step: 'any', placeholder: 'from MHz', 'aria-label': 'Scan from, MHz' });
  const toIn = h('input', { type: 'number', step: 'any', placeholder: 'to MHz', 'aria-label': 'Scan to, MHz' });
  const scanDo = (fn) => app.link && app.run(async () => { await fn(); paintScan(await app.link.scanStatus()); });
  const dualDo = (fn) => app.link && app.run(async () => { await fn(); paintDual(await app.link.dualStatus()); });
  const scan = h('div', {},
    h('div', { class: 'card' }, h('h3', {}, 'Scan'), scanBody,
      h('div', { class: 'row' },
        h('button', { class: 'primary', onclick: () => scanDo(() => app.link.scanStart('mem')) }, 'Scan channels'),
        h('button', { onclick: () => scanDo(() => app.link.scanStop()) }, 'Stop'),
        h('button', { onclick: () => scanDo(() => app.link.scanDelete()) , title: 'Until the scan ends' }, 'Leave this one out')),
      h('div', { class: 'row' }, fromIn, toIn,
        h('button', { onclick: () => scanDo(() => app.link.scanStart('vfo', Math.round(fromIn.value * 1e6), Math.round(toIn.value * 1e6))) }, 'Scan this range')),
      scanLogBody),
    h('div', { class: 'card' }, h('h3', {}, 'Dual watch'), dualBody,
      h('div', { class: 'row' },
        h('button', { onclick: () => dualDo(() => app.link.dualWatch(true)) }, 'On'),
        h('button', { onclick: () => dualDo(() => app.link.dualWatch(false)) }, 'Off'),
        h('button', { onclick: () => dualDo(() => app.link.dualSide(false)) }, 'Side A'),
        h('button', { onclick: () => dualDo(() => app.link.dualSide(true)) }, 'Side B'))));

  function paintScan(s) {
    scanBody.replaceChildren(pairs([['State', { idle: 'not scanning', seeking: 'looking', stopped: 'stopped on a signal' }[s.state]],
      ['Where', s.state === 'idle' ? '-' : `${s.channel ? `channel ${s.channel}, ` : ''}${mhz(s.freq)} MHz`],
      ['Left out', `${s.deleted} for now, ${s.skipped} always`]]));
    if (s.state === 'stopped' && scanLog[0]?.freq !== s.freq) {
      scanLog.unshift({ freq: s.freq, channel: s.channel, time: Date.now() });
      scanLog.length = Math.min(scanLog.length, 50);
      scanLogBody.replaceChildren(h('h3', {}, 'Stopped on'), dataTable(['Time', 'MHz', 'Channel'],
        scanLog.map((x) => [clock(x.time), mhz(x.freq), x.channel ?? ''])));
    }
  }
  function paintDual(d) {
    dualBody.replaceChildren(pairs([['Dual watch', d.on ? 'on' : 'off'], ['In use', `side ${d.side}`],
      ['Other side', d.otherRx ? `${mhz(d.otherRx)} MHz ${MODE_NAMES[d.otherMode] || ''}${d.otherMem ? `, channel ${d.otherIndex + 1}` : ''}` : '-']]));
  }
  async function readScan() {
    if (!app.link) return;
    try { paintScan(await app.link.scanStatus()); } catch (e) { scanBody.replaceChildren(h('p', { class: 'warn' }, e.message)); }
    try { paintDual(await app.link.dualStatus()); } catch (e) { dualBody.replaceChildren(h('p', { class: 'warn' }, e.message)); }
  }

  // -- Fox hunt ----------------------------------------------------------------------------------
  let foxOpen = false;
  const foxLevels = { x: [], values: [] };
  const foxBody = h('div'), foxChart = lineChart({ height: 180, yMin: -127, yMax: -60, xText: clock, label: 'Fox hunt level, dBm' });
  const fox = h('div', {}, h('div', { class: 'row' },
    h('button', { class: 'primary', onclick: () => foxDo('start') }, 'Start'), h('button', { onclick: () => foxDo('stop') }, 'Stop'),
    h('button', { onclick: () => foxDo('reset') }, 'Forget the maximum')), h('div', { class: 'card' }, foxBody, foxChart.box));
  const foxDo = (op) => app.link && app.run(async () => {
    await app.link.fox(op);
    if (op === 'start') { foxLevels.x = []; foxLevels.values = []; }
    await readFox();
  });
  async function readFox() {
    if (!app.link) return;
    let f;
    try { f = await app.link.foxState(); } catch (e) { foxBody.replaceChildren(h('p', { class: 'warn' }, e.message)); return; }
    foxOpen = f.active;
    foxBody.replaceChildren(pairs([['Level', f.active ? `${f.level} dBm` : 'closed'],
      ['Strongest', f.max === null ? '-' : `${f.max} dBm${f.distance !== null ? `, ${kmText(f.distance / 1000)} from here` : ''}${f.bearing !== null ? ` to ${compass(f.bearing)}` : ''}`]]));
    if (f.active) {
      foxLevels.x.push(Date.now()); foxLevels.values.push(f.level);
      if (foxLevels.x.length > HISTORY) { foxLevels.x.shift(); foxLevels.values.shift(); }
      foxChart.set({ x: foxLevels.x, series: [{ name: 'Level', values: foxLevels.values }] });
    }
  }

  // -- Signal over time ----------------------------------------------------------------------------
  const now = { x: [], rssi: [], squelch: [] };
  const signalChart = lineChart({ height: 220, yMin: -127, yMax: -60, xText: clock, label: 'Signal level, dBm' });
  const fileIn = h('select', { 'aria-label': 'Day', onchange: readSurvey }), surveyIn = h('select', { 'aria-label': 'Frequency', onchange: paintSurvey });
  const surveyChart = lineChart({ height: 220, yMin: -127, yMax: -60, xText: (t) => new Date(t).toISOString().slice(11, 19), label: 'Level of the survey, dBm' });
  const surveyTable = h('details', {});
  let survey = [];
  const signal = h('div', {}, h('div', { class: 'card' }, h('h3', {}, 'Now, dBm'), signalChart.box),
    h('div', { class: 'card' }, h('h3', {}, 'Coverage survey'),
      h('p', { class: 'muted' }, 'Levels with the position, kept by the setting gps_survey while the GPS has a fix. Times in UTC.'),
      h('div', { class: 'row' }, fileIn, surveyIn), surveyChart.box, surveyTable));

  app.on('status', (st) => {
    if (!st) return;
    now.x.push(Date.now()); now.rssi.push(st.op === 2 ? null : st.rssi); now.squelch.push(st.squelch ?? null);
    if (now.x.length > HISTORY) for (const k of Object.keys(now)) now[k].shift();
    if (visible && tabs.current === 'signal') paintSignal();
  });
  function paintSignal() {
    const series = [{ name: 'Signal', values: now.rssi }];
    if (now.squelch.some((v) => v !== null)) series.push({ name: 'Squelch', values: now.squelch, color: '--series-2' });
    signalChart.set({ x: now.x, series });
  }
  async function listSurveys() {
    if (!app.link) return;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty('/signal')).map((e) => e.name).filter((n) => /^\d{8}\.csv$/.test(n)).sort().reverse();
      fileIn.replaceChildren(...(files.length ? files.map((n) => h('option', { value: n }, `${n.slice(0, 4)}-${n.slice(4, 6)}-${n.slice(6, 8)}`))
        : [h('option', { value: '' }, 'no survey on the radio')]));
    });
    readSurvey();
  }
  async function readSurvey() {
    survey = [];
    if (app.link && fileIn.value) {
      await app.run(async () => {
        survey = parseCsv(textOf(await app.link.fsRead(`/signal/${fileIn.value}`))).slice(1).filter((r) => r.length >= 7)
          .map(([time, lat, lon, freq, mode, rssi, open]) => ({ time: Date.parse(time), lat, lon, freq, mode, rssi: Number(rssi), open }))
          .filter((r) => Number.isFinite(r.time) && Number.isFinite(r.rssi));
      });
    }
    const freqs = [...new Set(survey.map((r) => r.freq))];
    surveyIn.replaceChildren(...freqs.map((f) => h('option', { value: f }, `${mhz(Number(f))} MHz`)));
    surveyIn.hidden = !freqs.length;
    paintSurvey();
  }
  function paintSurvey() {
    const rowsNow = survey.filter((r) => r.freq === surveyIn.value);
    surveyChart.box.hidden = !rowsNow.length;
    surveyTable.hidden = !rowsNow.length;
    if (!rowsNow.length) return;
    surveyChart.set({ x: rowsNow.map((r) => r.time), series: [{ name: 'Level', values: rowsNow.map((r) => r.rssi) }] });
    surveyTable.replaceChildren(h('summary', {}, `Table, ${rowsNow.length} lines`), dataTable(['UTC', 'Latitude', 'Longitude', 'dBm', 'Squelch'],
      rowsNow.slice(0, 1000).map((r) => [new Date(r.time).toISOString().slice(11, 19), r.lat, r.lon, r.rssi, r.open === '1' ? 'open' : 'closed'])));
  }

  const tabs = parts([{ id: 'scope', title: 'Band scope', el: scope }, { id: 'scan', title: 'Scan, dual watch', el: scan },
    { id: 'fox', title: 'Fox hunt', el: fox }, { id: 'signal', title: 'Signal', el: signal }], (which) => {
    if (which !== 'scope') stopScope();
    if (which === 'scan') readScan();
    if (which === 'fox') readFox();
    if (which === 'signal') { paintSignal(); listSurveys(); }
  });
  root.append(h('h2', {}, 'Receive'), tabs.bar, scope, scan, fox, signal);
  listSurveys();

  app.on('connect', (link) => {
    link.on(EVT.SCOPE, drawSweep);
    link.on(EVT.SCAN, (p) => { if (visible) paintScan(parseScanStatus(p)); });
    link.on(EVT.DUAL, (p) => { if (visible) paintDual(parseDualStatus(p.subarray(1))); });
  });
  app.on('disconnect', () => { scopeOn = foxOpen = false; });
  return {
    show() {
      visible = true;
      app.wantEvents('receive', EVENTS.SCAN | EVENTS.DUAL);
      if (tabs.current === 'scan') readScan();
      if (tabs.current === 'signal') { paintSignal(); listSurveys(); }
      timer = setInterval(() => { if (app.link && tabs.current === 'fox' && foxOpen) readFox(); }, 500);
    },
    hide() { visible = false; clearInterval(timer); stopScope(); app.wantEvents('receive', 0); },
  };
}
