// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What was heard: the event log, the last stations, a plot of the APRS
// stations and waypoints around, sensors, weather balloons, pager messages.

import {
  EVT, LOG_KINDS, MODES, MODE_NAMES, logTime, logAverage, parseLogEvent, parseCsv, textOf, toCsv,
} from '../hostlink.js';
import { parseAprs, between, compass, kmText, parsePlace, posText } from '../places.js';
import { WEATHER } from '../messages.js';
import { fixedPlace } from '../settingsini.js';
import { polarPlot } from '../charts.js';
import { h, ago, ask, dataTable, download, mhz, parts, placeField } from '../ui.js';

export const id = 'heard';
export const title = 'Heard';

const READ_MAX = 15;     // Records of one answer
const STEP = 150;        // Records of one push of the button
const LOG_KEPT = 5000;
const STATION = 0, WAYPOINT = 1, BALLOON = 2;

export function init(root, app) {
  let visible = false, timer = null;

  // -- Event log ---------------------------------------------------------------------
  let records = [], logCount = 0, live = false;
  const kindIn = h('select', { 'aria-label': 'Kind', onchange: paintLog }, h('option', { value: '' }, 'All kinds'),
    [['2', 'Received'], ['1', 'Transmitted'], ['3', 'Messages'], ['4', 'Crashes']].map(([v, t]) => h('option', { value: v }, t)));
  const modeIn = h('select', { 'aria-label': 'Mode', onchange: paintLog }, h('option', { value: '' }, 'All modes'),
    Object.entries(MODES).map(([k, v]) => h('option', { value: v }, k.toUpperCase())));
  const textIn = h('input', { type: 'search', placeholder: 'Callsign, ID or MHz', 'aria-label': 'Search the log', oninput: paintLog });
  const liveIn = h('input', { type: 'checkbox', checked: true, onchange: () => setLive(liveIn.checked) });
  const logInfo = h('span', { class: 'muted' });
  const logBody = h('div', { class: 'card' });
  const more = h('button', { onclick: () => readLog(true) }, 'Older');
  const log = h('div', {},
    h('div', { class: 'row' }, kindIn, modeIn, textIn),
    h('div', { class: 'row' }, h('button', { onclick: () => readLog(false) }, 'Read newest'), more,
      h('label', {}, liveIn, ' live'), h('button', { onclick: saveLog }, 'Save CSV'),
      h('button', { class: 'danger', onclick: clearLog }, 'Clear'), logInfo),
    logBody);

  async function readLog(older) {
    if (!app.link) return;
    await app.run(async () => {
      const info = await app.link.logInfo();
      logCount = info.count;
      if (!older) records = [];
      const until = Math.min(logCount, records.length + STEP);
      while (records.length < until) {
        // Record 0 is the newest
        const got = await app.link.logRecords(records.length, Math.min(READ_MAX, until - records.length));
        if (!got.length) break;
        records.push(...got);
      }
      logInfo.textContent = `${records.length} of ${logCount} records read${info.on ? '' : '; the log is off (setting event_log)'}`;
    });
    paintLog();
  }

  async function setLive(on) {
    if (!app.link || live === on) return;
    live = on;
    await app.run(() => app.link.logEvents(on));
  }

  const who = (r) => (r.src || r.dst ? `${r.src || '?'} \u2192 ${r.dst || '?'}` : '');
  const level = (r) => {
    if (r.kind === 1) return `${r.extra * 50} mW`;
    if (r.kind !== 2) return '';
    const mean = logAverage(r);
    return `${r.rssi} dBm${mean === null ? '' : `, mean ${mean}`}`;
  };
  const cells = (r) => [logTime(r.time), LOG_KINDS[r.kind] || '?', MODE_NAMES[r.mode] || '?',
    mhz(r.freq) + (r.converter ? ' conv.' : ''), `${(r.length / 10).toFixed(1)} s`, level(r), who(r)];
  const HEAD = ['Time', 'Kind', 'Mode', 'MHz', 'Length', 'Level', 'Who'];

  function filtered() {
    const q = textIn.value.trim().toLowerCase();
    return records.filter((r) => (!kindIn.value || r.kind === Number(kindIn.value)) &&
      (!modeIn.value || r.mode === Number(modeIn.value)) &&
      (!q || cells(r).join(' ').toLowerCase().includes(q)));
  }
  function paintLog() {
    more.disabled = records.length >= logCount;
    const shown = filtered();
    logBody.replaceChildren(dataTable(HEAD, shown.slice(0, 500).map(cells), records.length ? 'No record like that.' : 'Not read yet, or empty.'));
  }
  function saveLog() { download('events.csv', toCsv([HEAD, ...filtered().map(cells)]), 'text/csv'); }
  async function clearLog() {
    if (!app.link || !await ask('Clear the event log?', 'All records on the radio are deleted.', 'Clear', true)) return;
    await app.run(() => app.link.command(0x66, Uint8Array.of(3), 10000));
    readLog(false);
  }

  // -- Last heard ----------------------------------------------------------------------
  const lastBody = h('div', { class: 'card' });
  const last = h('div', {}, h('div', { class: 'row' }, h('button', { onclick: readLast }, 'Refresh')), lastBody);
  async function readLast() {
    if (!app.link) return;
    await app.run(async () => {
      const list = await app.link.lastHeard();
      lastBody.replaceChildren(dataTable(['Station', 'Mode', 'Called', 'MHz', 'Level', 'Time'],
        list.map((r) => [r.src, MODE_NAMES[r.mode] || '?', r.dst, r.freq ? mhz(r.freq) : '',
          r.kind === 2 && r.rssi ? `${r.rssi} dBm` : '', logTime(r.time)]), 'Nobody heard.'));
    });
  }

  // -- Map -------------------------------------------------------------------------------
  const stations = new Map();   // name -> {position, comment, kind, time, count}
  let waypoints = [], balloons = [], listening = false;
  const place = placeField(parsePlace, paintMap);
  const plot = polarPlot({ kinds: [{ name: 'APRS station', color: '--series-1', shape: 'circle' },
    { name: 'Waypoint', color: '--series-2', shape: 'square' }, { name: 'Weather balloon', color: '--series-3', shape: 'diamond' }],
    onPick: (p) => app.toast(`${p.name}: ${posText(p.position)}`) });
  const mapTable = h('div', { class: 'card' });
  const mapNote = h('p', { class: 'muted' });
  const listenBtn = h('button', { onclick: () => listen(!listening) });
  const map = h('div', {},
    h('div', { class: 'row' }, h('label', {}, 'Own place'), place.input,
      h('button', { onclick: takePlace }, 'From the radio'), listenBtn,
      h('button', { onclick: () => { stations.clear(); paintMap(); } }, 'Forget stations')),
    mapNote, h('div', { class: 'card' }, plot.box), mapTable);

  async function takePlace() {
    await app.run(async () => {
      const p = app.link && await fixedPlace(app.link);
      if (p) place.set(`${p.lat.toFixed(5)} ${p.lon.toFixed(5)}`);
      else app.toast('The radio has no fixed place set (settings gps_fixed, gps_fixed_lat, gps_fixed_lon).', true);
    });
  }
  async function listen(on) {
    if (!app.link) return;
    if (on && app.status?.mode !== MODES.aprs) {
      app.toast('The radio hears APRS in the mode APRS: choose it on the page Status.', true);
      return;
    }
    if (await app.run(async () => { await app.link.kiss(on); return true; })) listening = on;
    paintMap();
  }
  function frame(p) {
    const a = parseAprs(p);
    if (!a) return;
    const old = stations.get(a.source);
    stations.set(a.source, { ...a, position: a.position || old?.position || null, time: Date.now(), count: (old?.count || 0) + 1 });
    if (visible && tabs.current === 'map') paintMap();
  }
  function paintMap() {
    listenBtn.textContent = listening ? 'Stop listening' : 'Listen to APRS';
    mapNote.textContent = listening ? `Listening: ${stations.size} stations heard since.`
      : 'Stations are collected while this page listens. North is up, the distance on a square root scale.';
    const here = place.place();
    const all = [
      ...[...stations].map(([name, s]) => ({ name, kind: STATION, position: s.position, text: s.comment, time: s.time })),
      ...waypoints.map((w) => ({ name: w.name, kind: WAYPOINT, position: w.position, text: '' })),
      ...balloons.filter((b) => b.position).map((b) => ({ name: b.serial, kind: BALLOON, position: b.position,
        text: `${b.altitude} m, ${b.climb.toFixed(1)} m/s`, time: Date.now() - b.age }))];
    const seen = here ? all.filter((p) => p.position).map((p) => ({ ...p, ...between(here, p.position) }))
      .sort((a, b) => a.km - b.km) : [];
    plot.set(seen);
    const kinds = ['APRS', 'Waypoint', 'Balloon'];
    const rows = (here ? [...seen, ...all.filter((p) => !p.position)] : all).map((p) => [p.name, kinds[p.kind],
      p.km === undefined ? '' : kmText(p.km), p.km === undefined ? '' : `${compass(p.bearing)} ${Math.round(p.bearing)}\u00b0`,
      p.position ? posText(p.position) : 'no position', p.text, p.time ? `${ago((Date.now() - p.time) / 1000)} ago` : '']);
    mapTable.replaceChildren(here ? '' : h('p', { class: 'warn' }, 'Set the own place to see distances and directions.'),
      dataTable(['Name', 'What', 'Distance', 'Direction', 'Position', 'Text', 'Heard'], rows));
  }
  async function readWaypoints() {
    if (!app.link) return;
    await app.run(async () => {
      const data = await app.link.fsReadOrNull('/gps/waypoints.csv');
      waypoints = data ? parseCsv(textOf(data)).filter((r) => r.length >= 3 && r[0] !== 'name' && Number.isFinite(Number(r[1])))
        .map((r) => ({ name: r[0], position: { lat: Number(r[1]), lon: Number(r[2]) } })) : [];
    });
    paintMap();
  }

  // -- Sensors and balloons ------------------------------------------------------------------
  const ookBody = h('div', { class: 'card' }), sondeBody = h('div', { class: 'card' });
  const sensors = h('div', {}, h('h3', {}, 'Remotes and sensors'), ookBody, h('h3', {}, 'Weather balloons'), sondeBody);
  async function readSensors() {
    const mode = app.status?.mode;
    if (mode === MODES.ook) {
      try {
        const st = await app.link.ookStatus(), list = await app.link.ookHeard();
        ookBody.replaceChildren(h('p', { class: 'muted' }, `Level ${st.level}, noise ${st.noise}${st.carrier ? ', carrier' : ''}`),
          dataTable(['What', 'Times', 'Heard'], list.map((o) => [o.text, o.repeats, `${ago(o.age / 1000)} ago`])),
          h('div', { class: 'row' }, h('button', { onclick: () => app.run(async () => { await app.link.ookClear(); readSensors(); }) }, 'Clear the list')));
      } catch (e) { ookBody.replaceChildren(h('p', { class: 'warn' }, `The radio does not receive remotes: ${e.message} (setting ook_rx)`)); }
    } else ookBody.replaceChildren(h('p', { class: 'muted' }, 'Heard in the mode OOK, usually on 433.92 MHz.'));
    if (mode === MODES.sonde) {
      try {
        balloons = await app.link.sondes();
        const here = place.place();
        sondeBody.replaceChildren(dataTable(['Serial', 'Height', 'Climb', 'Position', 'From here', 'Speed', 'Battery', 'Heard'],
          balloons.map((b) => {
            const d = here && b.position ? between(here, b.position) : null;
            return [b.serial, b.position ? `${b.altitude} m` : (b.encrypted ? 'encrypted' : ''),
              b.position ? `${b.climb.toFixed(1)} m/s${b.falling ? ', falling' : ''}` : '', b.position ? posText(b.position) : 'no position',
              d ? `${kmText(d.km)} ${compass(d.bearing)}` : (b.distance !== null ? `${kmText(b.distance / 1000)} ${compass(b.bearing)} of the radio` : ''),
              b.position ? `${Math.round(b.kmh)} km/h to ${compass(b.heading)}` : '', `${b.battery.toFixed(1)} V`, `${ago(b.age / 1000)} ago`];
          }), 'No balloon heard yet.'));
      } catch (e) { sondeBody.replaceChildren(h('p', { class: 'warn' }, e.message)); }
    } else sondeBody.replaceChildren(h('p', { class: 'muted' }, 'Heard in the mode SONDE, between 400 and 406 MHz.'));
  }

  // -- Pager messages --------------------------------------------------------------------------
  const pageBody = h('div', { class: 'card' });
  const pageSearch = h('input', { type: 'search', placeholder: 'Search', 'aria-label': 'Search pages', oninput: paintPages });
  let pageRows = [];
  const pages = h('div', {}, h('div', { class: 'row' }, h('button', { onclick: readPages }, 'Refresh'), pageSearch,
    h('button', { onclick: () => app.showMessages(WEATHER.id) }, 'Weather warnings')),
  h('p', { class: 'muted' }, 'Every page received, kept in /pocsag/pages.csv with the setting for it on.'), pageBody);
  async function readPages() {
    if (!app.link) return;
    await app.run(async () => {
      const data = await app.link.fsReadOrNull('/pocsag/pages.csv');
      pageRows = data ? parseCsv(textOf(data)).slice(1).reverse() : [];
    });
    paintPages();
  }
  function paintPages() {
    const q = pageSearch.value.trim().toLowerCase();
    pageBody.replaceChildren(dataTable(['Date', 'Time', 'RIC', 'Name', 'Function', 'Text'],
      pageRows.filter((r) => !q || r.join(' ').toLowerCase().includes(q)).slice(0, 500), 'No pages.'));
  }

  const shows = { log: () => { if (!records.length) readLog(false); setLive(liveIn.checked); }, last: readLast,
    map: readWaypoints, sensors: readSensors, pages: readPages };
  const tabs = parts([{ id: 'log', title: 'Event log', el: log }, { id: 'last', title: 'Last heard', el: last },
    { id: 'map', title: 'Map', el: map }, { id: 'sensors', title: 'Sensors, balloons', el: sensors },
    { id: 'pages', title: 'Pages, warnings', el: pages }], (which) => shows[which]());
  root.append(h('h2', {}, 'Heard'), tabs.bar, log, last, map, sensors, pages);
  paintLog(); paintMap();

  app.on('connect', (link) => {
    link.on(EVT.KISS, frame);
    link.on(EVT.LOG, (p) => {
      const r = parseLogEvent(p);
      if (!r) return;
      records.unshift(r);
      records.length = Math.min(records.length, LOG_KEPT);
      logCount++;
      if (visible && tabs.current === 'log') paintLog();
      if (visible && tabs.current === 'last') readLast();
    });
  });
  app.on('disconnect', () => { live = listening = false; records = []; logCount = 0; paintLog(); paintMap(); });
  return {
    show() {
      visible = true;
      if (app.link) shows[tabs.current]();
      timer = setInterval(() => {
        if (!app.link) return;
        if (tabs.current === 'sensors') readSensors();
        else if (tabs.current === 'map') {
          if (app.status?.mode === MODES.sonde) readSensors().then(paintMap); else paintMap();
        }
      }, 3000);
    },
    hide() { visible = false; clearInterval(timer); setLive(false); },
  };
}
