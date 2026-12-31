// SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Satellites: the element files of the radio, and the passes over a place,
// computed here (js/satellites.js).

import { bytesOf, textOf, fsJoin } from '../hostlink.js';
import { parsePlace, compass } from '../places.js';
import { fixedPlace } from '../settingsini.js';
import { parseTle, deepSpace, passes, tleText, tracker, RADIO_SATELLITES } from '../satellites.js';
import { h, dataTable, many, pickFiles, placeField, twoDigits, when } from '../ui.js';

export const id = 'satellites';
export const title = 'Satellites';

const DIR = '/sat', FILE = `${DIR}/companion.txt`;
const DAY_MS = 86400000, OLD_DAYS = 14;
const clock = (t) => { const d = new Date(t); return `${twoDigits(d.getHours())}:${twoDigits(d.getMinutes())}:${twoDigits(d.getSeconds())}`; };

export function init(root, app) {
  let satellites = [], timer = null, names = [];
  const place = placeField(parsePlace, compute);
  const daysIn = h('select', { 'aria-label': 'Days', onchange: compute }, [1, 2, 3].map((d) => h('option', { value: d }, d === 1 ? '24 hours' : `${d} days`)));
  const leastIn = h('select', { 'aria-label': 'Least elevation', onchange: compute }, [0, 10, 20, 40].map((d) => h('option', { value: d }, `above ${d}\u00b0`)));
  const onlyIn = h('select', { 'aria-label': 'Satellite', onchange: compute });
  const info = h('p', { class: 'muted' });
  const nowBody = h('div', { class: 'card' }), body = h('div', { class: 'card' });
  const chosen = h('div', { class: 'card', hidden: true });

  root.append(h('h2', {}, 'Satellites'),
    h('div', { class: 'row' }, h('label', {}, 'Own place'), place.input, h('button', { onclick: takePlace }, 'From the radio'),
      daysIn, leastIn, onlyIn),
    h('div', { class: 'row' }, h('button', { onclick: read }, 'Read from radio'), h('button', { onclick: open }, 'Open element file...')),
    info, chosen, h('h3', {}, 'Now'), nowBody, h('h3', {}, 'Passes'), body);

  async function takePlace() {
    await app.run(async () => {
      const p = app.link && await fixedPlace(app.link);
      if (p) place.set(`${p.lat.toFixed(5)} ${p.lon.toFixed(5)}`);
      else app.toast('The radio has no fixed place set (settings gps_fixed, gps_fixed_lat, gps_fixed_lon).', true);
    });
  }

  async function read() {
    if (!app.link) return;
    await app.run(async () => {
      const files = (await app.link.fsListOrEmpty(DIR)).filter((e) => /\.(txt|tle)$/i.test(e.name));
      satellites = [];
      let bad = 0;
      for (const f of files) {
        const r = parseTle(textOf(await app.link.fsRead(fsJoin(DIR, f.name))));
        satellites.push(...r.satellites);
        bad += r.bad;
      }
      info.textContent = files.length ? `${many(satellites.length, 'satellite')} in ${many(files.length, 'file')} of the radio${bad ? `, ${bad} damaged` : ''}.` +
        (satellites.length > RADIO_SATELLITES ? ` The radio takes the first ${RADIO_SATELLITES}.` : '')
        : 'No elements on the radio. Open a file of two-line elements (TLE), as published for amateur satellites, and choose.';
    });
    loaded();
  }

  /** Choose from a file and write the choice to the radio. */
  async function open() {
    const [file] = await pickFiles('.txt,.tle,text/plain');
    if (!file) return;
    const { satellites: all, bad } = parseTle(await file.text());
    const near = all.filter((e) => !deepSpace(e));
    const picked = new Set(near.length <= RADIO_SATELLITES ? near : near.filter((e) => names.includes(e.name)).slice(0, RADIO_SATELLITES));
    const filter = h('input', { type: 'search', placeholder: 'Filter', 'aria-label': 'Filter satellites', oninput: paint });
    const list = h('div', { class: 'scroll pick' }), count = h('span', { class: 'muted' });
    const write = h('button', { class: 'primary', onclick: async () => {
      if (!app.link) { app.toast('Not connected', true); return; }
      await app.run(async () => {
        const list2 = near.filter((e) => picked.has(e));
        for (const f of await app.link.fsListOrEmpty(DIR)) {
          // One list, so none is there twice with old elements
          if (/\.(txt|tle)$/i.test(f.name) && fsJoin(DIR, f.name) !== FILE) await app.link.fsRemove(fsJoin(DIR, f.name));
        }
        await app.link.fsStore(FILE, bytesOf(tleText(list2)));
        app.toast(`${many(list2.length, 'satellite')} written`);
        chosen.hidden = true;
        await read();
      });
    } }, 'Replace those on the radio');
    function paint() {
      const q = filter.value.trim().toLowerCase();
      list.replaceChildren(...near.filter((e) => !q || e.name.toLowerCase().includes(q)).slice(0, 300).map((e) =>
        h('label', {}, h('input', { type: 'checkbox', checked: picked.has(e), onchange: (ev) => {
          if (ev.target.checked) picked.add(e); else picked.delete(e);
          paintCount();
        } }), ` ${e.name}`)));
      paintCount();
    }
    function paintCount() {
      count.textContent = `${picked.size} of at most ${RADIO_SATELLITES}`;
      write.disabled = !picked.size || picked.size > RADIO_SATELLITES;
    }
    chosen.replaceChildren(h('h3', {}, file.name), h('p', { class: 'muted' }, `${many(near.length, 'satellite')}${all.length > near.length ? `; ${all.length - near.length} in high orbits left out, the radio does not compute them` : ''}${bad ? `; ${bad} damaged` : ''}.`),
      h('div', { class: 'row' }, filter, count, write, h('button', { onclick: () => { chosen.hidden = true; } }, 'Cancel')), list);
    chosen.hidden = false;
    paint();
  }

  function loaded() {
    names = satellites.map((s) => s.name);
    const was = onlyIn.value;
    onlyIn.replaceChildren(h('option', { value: '' }, 'All satellites'), ...names.map((n) => h('option', { value: n }, n)));
    onlyIn.value = names.includes(was) ? was : '';
    compute();
  }

  function compute() {
    const here = place.place();
    if (!here || !satellites.length) {
      body.replaceChildren(h('p', { class: 'muted' }, satellites.length ? 'Set the own place to compute passes.' : 'No satellites yet.'));
      now();
      return;
    }
    const from = Date.now(), found = [], failed = [];
    for (const s of satellites) {
      if (onlyIn.value && s.name !== onlyIn.value) continue;
      try { found.push(...passes(s, here, from, from + Number(daysIn.value) * DAY_MS)); } catch (e) { failed.push(`${s.name}: ${e.message}`); }
    }
    found.sort((a, b) => a.start - b.start);
    const age = Math.max(...satellites.map((s) => (from - s.epoch) / DAY_MS));
    body.replaceChildren(h('p', { class: age > OLD_DAYS ? 'warn' : 'muted' },
      `Times of this computer. The oldest elements are ${many(Math.round(age), 'day')} old${age > OLD_DAYS ? ': minutes off, load new ones' : ''}.${failed.length ? ` Left out: ${failed.join('; ')}.` : ''}`),
    dataTable(['Satellite', 'Rises', 'Highest', 'Sets', 'Elevation', 'Lasts'],
      found.filter((p) => p.elevation >= Number(leastIn.value)).slice(0, 300).map((p) => [p.elements.name,
        `${when(new Date(p.start)).slice(5, 10)} ${clock(p.start)} ${compass(p.startAz)}`, `${clock(p.peak)} ${compass(p.peakAz)}`,
        `${clock(p.end)} ${compass(p.endAz)}`, `${Math.round(p.elevation)}\u00b0`, `${Math.round((p.end - p.start) / 60000)} min`]), 'No pass in this time.'));
    now();
  }

  function now() {
    const here = place.place();
    const up = [];
    for (const s of here ? satellites : []) {
      try {
        const l = tracker(s, here)(Date.now());
        if (l.elevation >= 0) up.push([s.name, `${Math.round(l.azimuth)}\u00b0 ${compass(l.azimuth)}`, `${Math.round(l.elevation)}\u00b0`, `${Math.round(l.range)} km`,
          `${Math.round(-l.rate / 299792.458 * 145.9e6)} Hz`, `${Math.round(-l.rate / 299792.458 * 435e6)} Hz`]);
      } catch (e) { /* named with the passes */ }
    }
    nowBody.replaceChildren(dataTable(['Satellite', 'Direction', 'Elevation', 'Distance', 'Doppler at 145.9', 'at 435 MHz'], up, 'None above the horizon.'));
  }

  loaded();
  return {
    show() { if (app.link && !satellites.length) read(); timer = setInterval(now, 2000); },
    hide() { clearInterval(timer); },
  };
}
